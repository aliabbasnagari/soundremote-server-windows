#include <array>
#include <chrono>
#include <cstring>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <boost/asio/buffer.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/udp.hpp>

#include "pch.h"
#include "audio/CapturePipe.h"
#include "domain/Clients.h"
#include "network/NetDefines.h"
#include "network/Server.h"

namespace {
	using namespace std::chrono_literals;
	using namespace std::placeholders;
	using boost::asio::ip::udp;

	// 10 ms of 48 kHz 16 bit stereo
	constexpr size_t frameBytes = 480 * 2 * 2;

	using PcmCallback = std::function<void(std::span<const char>)>;

	class FakeCapture final : public IAudioCaptureBackend {
	public:
		explicit FakeCapture(PcmCallback& onPcm) : onPcm_(onPcm) {}
		bool startCapture(const std::wstring&, const Audio::Format& format, PcmCallback onPcm)
			override {
			format_ = format;
			onPcm_ = std::move(onPcm);
			return true;
		}
		void stopCapture() override { onPcm_ = nullptr; }
		bool resampleRequired() const override { return false; }
		Audio::Format capturedFormat() const override { return format_; }
		float getPeakValue() const override { return 0.0f; }
	private:
		PcmCallback& onPcm_;
		Audio::Format format_;
	};

	/// Sends audio through CapturePipe and Server to a real UDP socket.
	class CapturePipeTest : public testing::Test {
	protected:
		void SetUp() override {
			client_.non_blocking(true);
			clients_ = std::make_shared<Clients>();
			server_ = std::make_shared<Server>(client_.local_endpoint().port(), 0, context_, clients_);
			clients_->addClientsListener(std::bind(&Server::onClientsUpdate, server_.get(), _1));
			pipe_ = std::make_unique<CapturePipe>(L"id", std::make_unique<FakeCapture>(onPcm_),
				nullptr, server_, context_, false);
			clients_->addClientsListener(std::bind(&CapturePipe::onClientsUpdate, pipe_.get(), _1));
			pipe_->start();
		}

		std::vector<std::vector<char>> receivePackets(size_t count) {
			std::vector<std::vector<char>> packets;
			const auto deadline = std::chrono::steady_clock::now() + 2s;
			while (packets.size() < count && std::chrono::steady_clock::now() < deadline) {
				context_.run_for(5ms);
				std::array<char, 4096> buffer{};
				boost::system::error_code ec;
				const auto size = client_.receive(boost::asio::buffer(buffer), 0, ec);
				if (!ec) { packets.emplace_back(buffer.begin(), buffer.begin() + size); }
			}
			return packets;
		}

		boost::asio::io_context context_;
		udp::socket client_{ context_, udp::endpoint(boost::asio::ip::address_v4::loopback(), 0) };
		PcmCallback onPcm_;
		std::shared_ptr<Clients> clients_;
		std::shared_ptr<Server> server_;
		std::unique_ptr<CapturePipe> pipe_;
	};

	TEST_F(CapturePipeTest, SendsUncompressedAudioInFrames) {
		clients_->add(boost::asio::ip::address_v4::loopback(), Audio::Compression::none);
		std::vector<char> pcm(frameBytes * 2);
		for (size_t i = 0; i < pcm.size(); ++i) { pcm[i] = static_cast<char>(i * 7); }

		// Buffers from the device don't match the frame length
		onPcm_(std::span<const char>(pcm).first(frameBytes / 2));
		onPcm_(std::span<const char>(pcm).subspan(frameBytes / 2));
		const auto packets = receivePackets(2);

		ASSERT_EQ(packets.size(), 2u);
		for (size_t i = 0; i < packets.size(); ++i) {
			ASSERT_EQ(packets[i].size(), Net::Packet::audioDataOffset + frameBytes);
			EXPECT_EQ(packets[i][Net::Packet::categoryOffset],
				static_cast<char>(Net::Packet::Category::AudioDataUncompressed));
			EXPECT_EQ(0, std::memcmp(packets[i].data() + Net::Packet::audioDataOffset,
				pcm.data() + i * frameBytes, frameBytes));
		}
	}

	TEST_F(CapturePipeTest, SendsOpusAudio) {
		clients_->add(boost::asio::ip::address_v4::loopback(), Audio::Compression::kbps_128);
		std::vector<char> pcm(frameBytes);
		for (size_t i = 0; i < pcm.size(); ++i) { pcm[i] = static_cast<char>(i * 7); }

		onPcm_(pcm);
		const auto packets = receivePackets(1);

		ASSERT_EQ(packets.size(), 1u);
		EXPECT_GT(packets[0].size(), static_cast<size_t>(Net::Packet::audioDataOffset));
		EXPECT_LT(packets[0].size(), frameBytes);
		EXPECT_EQ(packets[0][Net::Packet::categoryOffset],
			static_cast<char>(Net::Packet::Category::AudioDataOpus));
	}

	TEST_F(CapturePipeTest, SendsNothingWhenMuted) {
		clients_->add(boost::asio::ip::address_v4::loopback(), Audio::Compression::none);
		const std::vector<char> pcm(frameBytes, 1);

		pipe_->setMuted(true);
		onPcm_(pcm);
		pipe_->setMuted(false);
		onPcm_(std::vector<char>(frameBytes, 2));
		const auto packets = receivePackets(1);

		ASSERT_EQ(packets.size(), 1u);
		EXPECT_EQ(packets[0].back(), 2);
	}
}
