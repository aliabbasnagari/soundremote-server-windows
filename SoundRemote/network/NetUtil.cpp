#include "NetUtil.h"

#ifdef _WIN32
#include <iphlpapi.h>
#include <WS2tcpip.h>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <sys/socket.h>
#endif

#include <algorithm>
#include <cassert>
#include <cstring>
#include <memory>

namespace {
	uint32_t readUInt32B(const std::span<char>& data, size_t offset) {
		assert((offset + 4) <= data.size_bytes());
		return (static_cast<unsigned char>(data[offset]) << 24)
			| (static_cast<unsigned char>(data[offset + 1]) << 16)
			| (static_cast<unsigned char>(data[offset + 2]) << 8)
			| static_cast<unsigned char>(data[offset + 3]);
	}

	uint32_t readUInt32L(const std::span<char>& data, size_t offset) {
		assert((offset + 4) <= data.size_bytes());
		return static_cast<unsigned char>(data[offset])
			| (static_cast<unsigned char>(data[offset + 1]) << 8)
			| (static_cast<unsigned char>(data[offset + 2]) << 16)
			| (static_cast<unsigned char>(data[offset + 3]) << 24);
	}

	uint16_t readUInt16B(const std::span<char>& data, size_t offset) {
		assert((offset + 2) <= data.size_bytes());
		return static_cast<unsigned char>(data[offset]) << 8
			| (static_cast<unsigned char>(data[offset + 1]));
	}

	uint16_t readUInt16L(const std::span<char>& data, size_t offset) {
		assert((offset + 2) <= data.size_bytes());
		return static_cast<unsigned char>(data[offset])
			| (static_cast<unsigned char>(data[offset + 1]) << 8);
	}

	uint8_t readUInt8(const std::span<char>& data, size_t offset) {
		assert((offset + 1) <= data.size_bytes());
		return data[offset];
	}

	void writeUInt32B(uint32_t value, const std::span<char>& dest, size_t offset) {
		assert((offset + 4) <= dest.size_bytes());
		dest[offset] = value >> 24;
		dest[offset + 1] = value >> 16;
		dest[offset + 2] = value >> 8;
		dest[offset + 3] = value >> 0;
	}

	void writeUInt16B(uint16_t value, const std::span<char>& dest, size_t offset) {
		assert((offset + 2) <= dest.size_bytes());
		dest[offset] = value >> 8;
		dest[offset + 1] = value >> 0;
	}

	void writeUInt16L(uint16_t value, const std::span<char>& dest, size_t offset) {
		assert((offset + 2) <= dest.size_bytes());
		dest[offset] = value >> 0;
		dest[offset + 1] = value >> 8;
	}

	void writeUInt8(uint8_t value, const std::span<char>& dest, size_t offset) {
		assert((offset + 1) <= dest.size_bytes());
		dest[offset] = value;
	}

	void writeHeader(Net::Packet::Category category, const std::span<char>& packetData) {
		writeUInt16B(Net::Packet::protocolSignature, packetData, Net::Packet::signatureOffset);
		writeUInt8(static_cast<Net::Packet::CategoryType>(category), packetData,
			Net::Packet::categoryOffset);
		writeUInt16B(static_cast<Net::Packet::SizeType>(packetData.size_bytes()), packetData,
			Net::Packet::sizeOffset);
	}

	void writeAck(Net::Packet::RequestIdType requestId, const std::span<char>& packetData) {
		writeUInt16B(requestId, packetData, Net::Packet::dataOffset);
	}
};

#ifdef _WIN32
std::forward_list<std::wstring> Net::getLocalAddresses() {
	// Allocate MIB_IPADDRTABLE
	std::vector<char> buffer{ sizeof(MIB_IPADDRTABLE) };
	MIB_IPADDRTABLE* addrTable = reinterpret_cast<MIB_IPADDRTABLE*>(buffer.data());
	DWORD addrTableSize = 0;
	if (ERROR_INSUFFICIENT_BUFFER == GetIpAddrTable(addrTable, &addrTableSize, 0)) {
		buffer.resize(addrTableSize);
		addrTable = reinterpret_cast<MIB_IPADDRTABLE*>(buffer.data());
	}

	// Fill MIB_IPADDRTABLE
	if (NO_ERROR != GetIpAddrTable(addrTable, &addrTableSize, 0)) {
		return {};
	}

	// Get addresses from MIB_IPADDRTABLE
	std::forward_list<std::wstring> result;
	// For an IPv4 address, buffer should be large enough to hold at least 16 characters.
	std::wstring addr(16, 0);
	IN_ADDR IPAddr{};
	for (int i = addrTable->dwNumEntries - 1; i >= 0; --i) {
		IPAddr.S_un.S_addr = static_cast<u_long>(addrTable->table[i].dwAddr);
		auto res = InetNtopW(AF_INET, &IPAddr, addr.data(), addr.size());
		if (res == nullptr) {
			return {};
		}
		// Trim extra 0s at the end
		result.push_front(addr.c_str());
	}
	return result;
}
#else
std::forward_list<std::wstring> Net::getLocalAddresses() {
	ifaddrs* interfaces = nullptr;
	if (0 != getifaddrs(&interfaces)) {
		return {};
	}
	std::unique_ptr<ifaddrs, void (*)(ifaddrs*)> guard{ interfaces, freeifaddrs };

	std::forward_list<std::wstring> result;
	for (const ifaddrs* iface = interfaces; iface != nullptr; iface = iface->ifa_next) {
		if (iface->ifa_addr == nullptr || iface->ifa_addr->sa_family != AF_INET) {
			continue;
		}
		char addr[INET_ADDRSTRLEN] = {};
		const auto* sa = reinterpret_cast<const sockaddr_in*>(iface->ifa_addr);
		if (inet_ntop(AF_INET, &sa->sin_addr, addr, sizeof(addr)) == nullptr) {
			continue;
		}
		std::wstring wide;
		wide.reserve(std::strlen(addr));
		for (const char* p = addr; *p != '\0'; ++p) {
			wide.push_back(static_cast<wchar_t>(static_cast<unsigned char>(*p)));
		}
		result.push_front(wide);
	}
	return result;
}
#endif

std::optional<Audio::Compression> Net::compressionFromNetworkValue(
	Net::Packet::CompressionType compression) {
	switch (compression) {
	case 0:
		return Audio::Compression::none;
	case 1:
		return Audio::Compression::kbps_64;
	case 2:
		return Audio::Compression::kbps_128;
	case 3:
		return Audio::Compression::kbps_192;
	case 4:
		return Audio::Compression::kbps_256;
	case 5:
		return Audio::Compression::kbps_320;
	default:
		return std::nullopt;
	}
}

std::vector<char> Net::createAudioPacket(
	Net::Packet::Category category,
	Net::Packet::SequenceNumberType sequenceNumber,
	const std::span<const char>& audioData
) {
	std::vector<char> packet(
		Net::Packet::headerSize + Net::Packet::sequenceNumberSize + audioData.size_bytes());
	std::span<char> packetData{ packet.data(), packet.size() };
	writeHeader(category, packetData);
	writeUInt32B(sequenceNumber, packetData, Net::Packet::dataOffset);
	std::copy_n(audioData.data(), audioData.size_bytes(),
		packet.data() + Net::Packet::audioDataOffset);
	return packet;
}

std::vector<char> Net::createKeepAlivePacket() {
	std::vector<char> packet(Net::Packet::headerSize);
	writeHeader(Net::Packet::Category::ServerKeepAlive, { packet.data(), packet.size() });
	return packet;
}

std::vector<char> Net::createDisconnectPacket() {
	std::vector<char> packet(Net::Packet::headerSize);
	writeHeader(Net::Packet::Category::Disconnect, { packet.data(), packet.size() });
	return packet;
}

std::vector<char> Net::createAckConnectPacket(Net::Packet::RequestIdType requestId) {
	std::vector<char> packet(Net::Packet::headerSize + Net::Packet::ackSize);
	std::span<char> packetData{ packet.data(), packet.size() };
	writeHeader(Net::Packet::Category::Ack, packetData);
	writeAck(requestId, packetData);
	writeUInt8(Net::protocolVersion, packetData, Net::Packet::ackCustomDataOffset);
	return packet;
}

std::vector<char> Net::createAckSetFormatPacket(Net::Packet::RequestIdType requestId) {
	std::vector<char> packet(Net::Packet::headerSize + Net::Packet::ackSize);
	std::span<char> packetData{ packet.data(), packet.size() };
	writeHeader(Net::Packet::Category::Ack, packetData);
	writeAck(requestId, packetData);
	return packet;
}

Net::Packet::Category Net::getPacketCategory(const std::span<char>& packet) {
	if (packet.size_bytes() < Packet::headerSize) {
		return Net::Packet::Category::Error;
	}
	const Packet::SignatureType signature = readUInt16B(packet, 0);
	if (signature != Packet::protocolSignature) {
		return Net::Packet::Category::Error;
	}
	return static_cast<Net::Packet::Category>(readUInt8(packet, Net::Packet::categoryOffset));
}

std::optional<Keystroke> Net::getKeystroke(const std::span<char>& packet) {
	if (static_cast<int>(packet.size()) < Packet::dataOffset + Packet::keystrokeSize) {
		return std::nullopt;
	}
	int offset = Packet::dataOffset;
	Packet::KeyType key = readUInt8(packet, offset);
	offset += sizeof(key);
	Packet::ModsType mods = readUInt8(packet, offset);
	return Keystroke{ static_cast<int>(key), static_cast<int>(mods) };
}

std::optional<Net::Packet::ConnectData> Net::getConnectData(const std::span<char>& packet) {
	if (static_cast<int>(packet.size()) < Packet::dataOffset + Packet::ConnectData::size) {
		return std::nullopt;
	}
	int offset = Packet::dataOffset;
	Net::Packet::ConnectData data{};
	data.protocol = readUInt8(packet, offset);
	offset += sizeof(Net::Packet::ProtocolVersionType);
	data.requestId = readUInt16B(packet, offset);
	offset += sizeof(Net::Packet::RequestIdType);
	data.compression = readUInt8(packet, offset);
	return data;
}

std::optional<Net::Packet::SetFormatData> Net::getSetFormatData(const std::span<char>& packet) {
	if (static_cast<int>(packet.size()) < Packet::dataOffset + Packet::SetFormatData::size) {
		return std::nullopt;
	}
	int offset = Packet::dataOffset;
	Net::Packet::SetFormatData data{};
	data.requestId = readUInt16B(packet, offset);
	offset += sizeof(Net::Packet::RequestIdType);
	data.compression = readUInt8(packet, offset);
	return data;
}
