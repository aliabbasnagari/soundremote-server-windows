#include "AudioCapture.h"

#include <Audioclient.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>

#include <boost/asio/error.hpp>

#include <cmath>

#include "common/Util.h"
#include "platform/win/WaveFormatUtil.h"

using namespace boost::asio;
using namespace std::chrono_literals;
using namespace Audio;

//Anon namespace for helpers
namespace {
    class BufferReleaser {
    public:
        BufferReleaser(IAudioCaptureClient* client, UINT32 nFrames) :
            client_(client), nFrames_(nFrames) {
            assert(client != nullptr);
        }
        HRESULT release() {
            released_ = true;
            return client_->ReleaseBuffer(nFrames_);
        }
        ~BufferReleaser() {
            if (released_) return;
            HRESULT hr = release();
            // If destructor was called and buffer isn't released yet means the capture is
            // being stopped.
            if (FAILED(hr)) {
                Util::showError(
                    Audio::audioErrorText(hr, Audio::Location::CAPTURE_ACC_RELEASEBUFFER));
            }
        }
        BufferReleaser(const BufferReleaser&) = delete;
    private:
        IAudioCaptureClient* client_ = nullptr;
        UINT32 nFrames_ = 0;
        bool released_ = false;
    };
};

AudioCapture::AudioCapture(boost::asio::io_context& ioContext)
    : ioContext_(ioContext), timer_(ioContext, std::chrono::steady_clock::now()) {
}

AudioCapture::~AudioCapture() {
    if (capturing_) {
        stopCapture();
    }
}

bool AudioCapture::startCapture(
    const std::wstring& deviceId,
    const Audio::Format& requestedFormat,
    std::function<void(std::span<const char>)> onPcm
) {
    constexpr int REFTIMES_PER_SEC = 10'000'000;
    constexpr int REFTIMES_PER_MILLISEC = 10'000;

    HRESULT hr;
    hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED | COINIT_DISABLE_OLE1DDE);
    throwOnError(hr, Audio::Location::CAPTURE_COINITIALIZE);
    coUninitializer_ = std::make_unique<CoUninitializer>();

    CComPtr<IMMDeviceEnumerator> enumerator;
    hr = enumerator.CoCreateInstance(__uuidof(MMDeviceEnumerator));
    throwOnError(hr, Audio::Location::CAPTURE_COCREATEINSTANCE);

    CComPtr<IMMDevice> device;
    hr = enumerator->GetDevice(deviceId.c_str(), &device);
    throwOnError(hr, Audio::Location::CAPTURE_GETDEVICE);

    hr = device->Activate(__uuidof(IAudioMeterInformation), CLSCTX_ALL, nullptr,
        reinterpret_cast<void**>(&meterInfo_));
    throwOnError(hr, Audio::Location::CAPTURE_ACTIVATE_METERINFO);

    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
        reinterpret_cast<void**>(&audioClient_));
    throwOnError(hr, Audio::Location::CAPTURE_ACTIVATE_AUDIOCLIENT);

    CComPtr<IMMEndpoint> endpoint;
    hr = device->QueryInterface(IID_PPV_ARGS(&endpoint));
    throwOnError(hr, Audio::Location::CAPTURE_QUERY_ENDPOINT);

    EDataFlow deviceFlow;
    hr = endpoint->GetDataFlow(&deviceFlow);
    throwOnError(hr, Audio::Location::CAPTURE_ENDPOINT_GETDATAFLOW);

// Figure out capture wave format
    WaveFormat requestedWaveFormat(createWaveFormat(requestedFormat));
    if (nullptr == requestedWaveFormat.get()) {
        throwOnError(E_OUTOFMEMORY, Audio::Location::CAPTURE_MEMALLOC);
    }
    WAVEFORMATEXTENSIBLE* pSupportedFormat = nullptr;
    hr = audioClient_->IsFormatSupported(AUDCLNT_SHAREMODE_SHARED,
        reinterpret_cast<WAVEFORMATEX*>(requestedWaveFormat.get()),
        reinterpret_cast<WAVEFORMATEX**>(&pSupportedFormat));
    supportedWaveFormat_.reset(pSupportedFormat);
    pSupportedFormat = nullptr;

    switch (hr) {
    // requested format is supported, supportedWaveFormat_ is NULL
    case S_OK:
        resampleRequired_ = false;
        supportedWaveFormat_.reset(
            reinterpret_cast<PWAVEFORMATEXTENSIBLE>(CoTaskMemAlloc(sizeof(WAVEFORMATEXTENSIBLE))));
        if (nullptr == supportedWaveFormat_.get()) {
            throwOnError(E_OUTOFMEMORY, Audio::Location::CAPTURE_MEMALLOC);
        }
        *supportedWaveFormat_ = *requestedWaveFormat;
        break;

    // requested format is not supported, supportedWaveFormat_ was initialized
    case S_FALSE:
        resampleRequired_ = true;
        break;

    // requested format is not supported, supportedWaveFormat_ is NULL
    case AUDCLNT_E_UNSUPPORTED_FORMAT:
        resampleRequired_ = true;
        hr = audioClient_->GetMixFormat(reinterpret_cast<WAVEFORMATEX**>(&pSupportedFormat));
        throwOnError(hr, Audio::Location::CAPTURE_AC_GETMIXFORMAT);
        supportedWaveFormat_.reset(pSupportedFormat);
        pSupportedFormat = nullptr;
        break;
    
    default:
        throwOnError(hr, Audio::Location::CAPTURE_AC_ISFORMATSUPPORTED);
        break;
    }

    capturedFormat_ = toAudioFormat(*supportedWaveFormat_);

// Initialize AudioClient
    DWORD streamFlags = (eRender == deviceFlow) ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0;
    //REFERENCE_TIME hnsRequestedDuration = REFTIMES_PER_SEC;
    REFERENCE_TIME hnsRequestedDuration = 0;        // Requested buffer duration
    hr = audioClient_->Initialize(
        AUDCLNT_SHAREMODE_SHARED,
        streamFlags,
        hnsRequestedDuration,
        0,
        reinterpret_cast<WAVEFORMATEX*>(supportedWaveFormat_.get()),
        nullptr);
    throwOnError(hr, deviceFlow == eCapture ?
        Audio::Location::CAPTURE_AC_INITIALIZE_CAPTURE :
        Audio::Location::CAPTURE_AC_INITIALIZE_RENDER);

// Get the size of the allocated buffer.
    UINT32 bufferFrameCount;
    hr = audioClient_->GetBufferSize(&bufferFrameCount);
    throwOnError(hr, Audio::Location::CAPTURE_AC_GETBUFFERSIZE);

    hr = audioClient_->GetService(IID_PPV_ARGS(&captureClient_));
    throwOnError(hr, Audio::Location::CAPTURE_AC_GETSERVICE);

// Calculate the actual duration of the allocated buffer.
    REFERENCE_TIME hnsActualDuration = static_cast<REFERENCE_TIME>(
        static_cast<double>(REFTIMES_PER_SEC) * bufferFrameCount /
        supportedWaveFormat_->Format.nSamplesPerSec);
    bufferDuration_ = BufferDuration(hnsActualDuration);
    timerPeriod_ = bufferDuration_ / 2;

// Silence compensation buffer
    const std::chrono::duration<double> periodSeconds = timerPeriod_;
    silenceBufferSize_ =
        std::lround(supportedWaveFormat_->Format.nSamplesPerSec * periodSeconds.count()) *
        supportedWaveFormat_->Format.nBlockAlign;
    silenceBuffer_.assign(silenceBufferSize_, 0);
    uncompensatedSilenceDuration_ = BufferDuration::zero();

    onPcm_ = std::move(onPcm);
    capturing_ = true;

    hr = audioClient_->Start();
    Audio::throwOnError(hr, Audio::Location::CAPTURE_AC_START);

    scheduleTimer();
    return true;
}

void AudioCapture::stopCapture() {
    capturing_ = false;
    if (audioClient_) {
        const HRESULT hr = audioClient_->Stop();
        if (FAILED(hr)) {
            // Shouldn't throw from a stop path, so just show the error.
            Util::showError(Audio::audioErrorText(hr, Audio::Location::CAPTURE_AC_STOP));
        }
    }
    timer_.cancel();
}

void AudioCapture::drainPackets() {
    HRESULT hr;
    UINT32 packetLength = 0;
    hr = captureClient_->GetNextPacketSize(&packetLength);
    Audio::throwOnError(hr, Audio::Location::CAPTURE_ACC_GETNEXTPACKETSIZE);

    // Silence compensation
    if (packetLength == 0) {
        uncompensatedSilenceDuration_ += timerPeriod_;
        if (uncompensatedSilenceDuration_ >= bufferDuration_) {
            onPcm_({ reinterpret_cast<const char*>(silenceBuffer_.data()), silenceBufferSize_ });
            uncompensatedSilenceDuration_ -= timerPeriod_;
        }
        return;
    }
    uncompensatedSilenceDuration_ = BufferDuration::zero();

    while (packetLength != 0) {
        BYTE* pData;
        UINT32 numFramesAvailable;
        DWORD flags;
        hr = captureClient_->GetBuffer(
            &pData,
            &numFramesAvailable,
            &flags, nullptr, nullptr);
        Audio::throwOnError(hr, Audio::Location::CAPTURE_ACC_GETBUFFER);
        BufferReleaser bufferReleaser(captureClient_, numFramesAvailable);

        //if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {}
        const auto size = numFramesAvailable * supportedWaveFormat_->Format.nBlockAlign;
        onPcm_({ reinterpret_cast<const char*>(pData), size });

        hr = bufferReleaser.release();
        Audio::throwOnError(hr, Audio::Location::CAPTURE_ACC_RELEASEBUFFER);

        hr = captureClient_->GetNextPacketSize(&packetLength);
        Audio::throwOnError(hr, Audio::Location::CAPTURE_ACC_GETNEXTPACKETSIZE);
    }
}

void AudioCapture::scheduleTimer() {
    timer_.expires_at(timer_.expiry() + timerPeriod_);
    timer_.async_wait([this](const boost::system::error_code& ec) { onTimer(ec); });
}

void AudioCapture::onTimer(const boost::system::error_code& ec) {
    if (ec) {
        if (ec != boost::asio::error::operation_aborted) {
            throw std::runtime_error(Util::makeAppErrorText("Timer1", ec.what()));
        }
        return;
    }
    if (!capturing_) {
        return;
    }
    drainPackets();
    if (capturing_) {
        scheduleTimer();
    }
}

bool AudioCapture::resampleRequired() const {
    return resampleRequired_;
}

Audio::Format AudioCapture::capturedFormat() const {
    return capturedFormat_;
}

float AudioCapture::getPeakValue() const {
    if (!meterInfo_) {
        return -1;
    }
    float result;
    const HRESULT hr = meterInfo_->GetPeakValue(&result);
    if (hr != S_OK) {
        return -1;
    }
    return result;
}