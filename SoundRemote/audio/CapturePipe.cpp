#include "CapturePipe.h"

#include <stdexcept>
#include <unordered_set>
#include <vector>

#include "common/Util.h"
#include "domain/Clients.h"
#include "EncoderOpus.h"
#include "network/Server.h"

Net::Packet::SequenceNumberType CapturePipe::audioSequenceNumber_ = 1u;

CapturePipe::CapturePipe(
    const std::wstring& deviceId,
    std::unique_ptr<IAudioCaptureBackend> audioCapture,
    ResamplerFactory resamplerFactory,
    std::shared_ptr<Server> server,
    boost::asio::io_context& ioContext,
    bool muted
) : io_context_(ioContext), device_(deviceId), audioCapture_(std::move(audioCapture)),
    resamplerFactory_(std::move(resamplerFactory)), server_(server), muted_(muted) {
    opusInputSize_ = EncoderOpus::getInputSize(
        EncoderOpus::getFrameSize(Audio::Opus::SampleRate::khz_48), Audio::Opus::Channels::stereo);
}

CapturePipe::~CapturePipe() {
    stop();
}

void CapturePipe::start() {
    const bool started = audioCapture_->startCapture(device_, requestedFormat_,
        [this](std::span<const char> pcmAudio) { onPcm(pcmAudio); });
    if (!started) {
        throw std::runtime_error(Util::makeAppErrorText("CapturePipe::start",
            "audio capture could not be started"));
    }
    if (audioCapture_->resampleRequired()) {
        audioResampler_ = resamplerFactory_(audioCapture_->capturedFormat(), requestedFormat_);
    }
}

float CapturePipe::getPeakValue() const {
    return audioCapture_->getPeakValue();
}

void CapturePipe::setMuted(bool muted) {
    muted_ = muted;
}

void CapturePipe::onClientsUpdate(std::forward_list<ClientInfo> clients) {
    std::unordered_set<Audio::Compression> newCompressions;
    std::unordered_set<Audio::Compression> existingCompressions;
    for (auto&& client : clients) {
        if (encoders_.contains(client.compression)) {
            existingCompressions.insert(client.compression);
        } else {
            newCompressions.insert(client.compression);
        }
    }

    if (newCompressions.empty() && existingCompressions.size() == encoders_.size()) {
        return;
    }

    std::erase_if(encoders_, [&](const auto& item) {
        return !existingCompressions.contains(item.first);
    });
    for (auto&& it: newCompressions) {
        if (it == Audio::Compression::none) {
            encoders_[it] = std::unique_ptr<EncoderOpus>();
        } else {
            encoders_[it] = std::make_unique<EncoderOpus>(it, Audio::Opus::SampleRate::khz_48,
                Audio::Opus::Channels::stereo);
        }
    }
}

void CapturePipe::stop() {
    if (audioCapture_) {
        audioCapture_->stopCapture();
    }
    audioResampler_.reset();
}

void CapturePipe::onPcm(std::span<const char> pcmAudio) {
    if (!muted_) {
        auto server = server_.lock();
        if (server && haveClients()) {
            process(pcmAudio, server);
        }
    }
}

bool CapturePipe::haveClients() const {
    return !encoders_.empty();
}

void CapturePipe::process(std::span<const char> pcmAudio, std::shared_ptr<Server> server) {
    if (audioResampler_) {
        std::vector<char> resampled;
        audioResampler_->process(pcmAudio, resampled);
        if (!resampled.empty()) {
            pcmAudioBuffer_.sputn(resampled.data(), resampled.size());
        }
    } else {
        pcmAudioBuffer_.sputn(pcmAudio.data(), pcmAudio.size());
    }
    while (pcmAudioBuffer_.data().size() >= opusInputSize_) {
        for (auto&& [compression, encoder] : encoders_) {
            if (compression == Audio::Compression::none) {
                std::vector<char> uncompressed(opusInputSize_);
                std::copy_n(
                    reinterpret_cast<const char *>(pcmAudioBuffer_.data().data()),
                    opusInputSize_,
                    uncompressed.data()
                );
                server->sendAudio(compression, audioSequenceNumber_,  uncompressed);
            } else {
                std::vector<char> encodedPacket(Audio::Opus::maxPacketSize);
                const auto packetSize = encoder->encode(
                    static_cast<const char*>(pcmAudioBuffer_.data().data()),
                    encodedPacket.data()
                );
                encodedPacket.resize(packetSize);
                if (packetSize > 0) {
                    server->sendAudio(compression, audioSequenceNumber_, encodedPacket);
                }
            }
        }
        ++audioSequenceNumber_;
        pcmAudioBuffer_.consume(opusInputSize_);
    }
}