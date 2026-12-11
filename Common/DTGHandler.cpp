/*
 *   Copyright (C) 2026 by the HamThings network
 *
 *   This program is free software; you can redistribute it and/or modify
 *   it under the terms of the GNU General Public License as published by
 *   the Free Software Foundation; either version 2 of the License, or
 *   (at your option) any later version.
 *
 *   This program is distributed in the hope that it will be useful,
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *   GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *   along with this program; if not, write to the Free Software
 *   Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 */

#include <algorithm>
#include <cassert>
#include <cstring>
#include <vector>

#include "RepeaterHandler.h"
#include "DTGHandler.h"
#include "SHA256.h"
#include "Log.h"

// Packet types
const unsigned char DTG_CONNECT    = 0x01U;
const unsigned char DTG_CHALLENGE  = 0x02U;
const unsigned char DTG_AUTH       = 0x03U;
const unsigned char DTG_ACK        = 0x04U;
const unsigned char DTG_NAK        = 0x05U;
const unsigned char DTG_POLL       = 0x06U;
const unsigned char DTG_DISCONNECT = 0x07U;
const unsigned char DTG_DISC_ACK   = 0x08U;
const unsigned char DTG_INFO       = 0x09U;
const unsigned char DTG_VOICE      = 0x10U;
const unsigned char DTG_TEXT       = 0x20U;

// NAK reasons
const unsigned char DTG_NAK_NOT_REGISTERED = 0x01U;
const unsigned char DTG_NAK_WRONG_PASSWORD = 0x02U;
const unsigned char DTG_NAK_NOT_LOGGED_IN  = 0x03U;
const unsigned char DTG_NAK_VERSION        = 0x04U;
const unsigned char DTG_NAK_SERVER_FULL    = 0x05U;

const unsigned char  DTG_VERSION       = 1U;
const unsigned int   DTG_HEADER_LENGTH = 12U;		// "DTG" + type + module callsign
const unsigned int   DTG_NONCE_LENGTH  = 16U;
const unsigned int   DTG_HMAC_LENGTH   = 32U;
const unsigned int   DTG_SOFTWARE_LENGTH = 16U;
const unsigned int   DTG_VOICE_LENGTH  = DTG_HEADER_LENGTH + 2U + 1U + RADIO_HEADER_LENGTH_BYTES + DV_FRAME_LENGTH_BYTES;	// 68
const unsigned int   DTG_TEXT_LENGTH   = 20U;
const unsigned int   DTG_INFO_LENGTH   = 244U;
const unsigned int   DTG_BUFFER_LENGTH = 200U;

const unsigned int   DTG_POLL_SECS       = 5U;
const unsigned int   DTG_INACTIVITY_SECS = 30U;
const unsigned int   DTG_STREAM_MSECS    = 2000U;
const unsigned int   DTG_DISCONNECT_TRIES = 3U;
const unsigned int   DTG_INFO_SECS        = 1U;	// how often a change of the station data is looked for

unsigned int  CDTGHandler::m_maxLinks = 0U;
CDTGHandler** CDTGHandler::m_links = NULL;

std::string   CDTGHandler::m_names[DTG_MAX_NETWORKS];
std::string   CDTGHandler::m_addresses[DTG_MAX_NETWORKS];
unsigned int  CDTGHandler::m_ports[DTG_MAX_NETWORKS];
std::string   CDTGHandler::m_passwords[DTG_MAX_NETWORKS];
std::string   CDTGHandler::m_software;
GATEWAY_TYPE  CDTGHandler::m_gatewayType = GT_REPEATER;
std::string   CDTGHandler::m_versionInfo;

// HMAC-SHA256 (RFC 2104)
static void hmacSHA256(const std::string& key, const unsigned char* message, unsigned int length, unsigned char* out)
{
	const unsigned int BLOCK = 64U;

	unsigned char k[BLOCK];
	::memset(k, 0x00U, BLOCK);

	if (key.size() > BLOCK) {
		CSHA256 sha;
		sha.buffer((const unsigned char*)key.data(), key.size(), k);
	} else {
		::memcpy(k, key.data(), key.size());
	}

	std::vector<unsigned char> inner(BLOCK + length);
	for (unsigned int i = 0U; i < BLOCK; i++)
		inner[i] = k[i] ^ 0x36U;
	::memcpy(inner.data() + BLOCK, message, length);

	unsigned char innerHash[SHA256_DIGEST_SIZE];
	CSHA256 sha1;
	sha1.buffer(inner.data(), inner.size(), innerHash);

	unsigned char outer[BLOCK + SHA256_DIGEST_SIZE];
	for (unsigned int i = 0U; i < BLOCK; i++)
		outer[i] = k[i] ^ 0x5CU;
	::memcpy(outer + BLOCK, innerHash, SHA256_DIGEST_SIZE);

	CSHA256 sha2;
	sha2.buffer(outer, BLOCK + SHA256_DIGEST_SIZE, out);

	::memset(k, 0x00U, BLOCK);
	::memset(inner.data(), 0x00U, inner.size());
	::memset(outer, 0x00U, BLOCK);
}

static std::string padName(const std::string& name)
{
	std::string ret = name.substr(0U, LONG_CALLSIGN_LENGTH);
	ret.resize(LONG_CALLSIGN_LENGTH, ' ');
	return ret;
}

CDTGHandler::CDTGHandler(CRepeaterHandler* handler, const std::string& repeater, unsigned int network) :
m_destination(handler),
m_repeater(repeater),
m_network(network),
m_name(padName(m_names[network])),
m_socket("", 0U),
m_open(false),
m_address(),
m_port(m_ports[network]),
m_state(DTGS_CONNECTING),
m_tryTimer(1000U, 1U),
m_tryCount(0U),
m_pollTimer(1000U, DTG_POLL_SECS),
m_inactivityTimer(1000U, DTG_INACTIVITY_SECS),
m_infoTimer(1000U, DTG_INFO_SECS),
m_info(),
m_txId(0x00U),
m_rxStreamId(0x00U),
m_rxId(0x00U),
m_rxSeq(0x00U),
m_rxHeader(),
m_rxTimer(1000U, 0U, DTG_STREAM_MSECS)
{
	assert(handler != NULL);

	m_repeater.resize(LONG_CALLSIGN_LENGTH, ' ');
	m_address.s_addr = INADDR_NONE;
	::memset(m_txHeader, 0x00U, RADIO_HEADER_LENGTH_BYTES);

	m_open = m_socket.open();
}

CDTGHandler::~CDTGHandler()
{
	if (m_open)
		m_socket.close();
}

void CDTGHandler::initialise(unsigned int maxLinks)
{
	assert(maxLinks > 0U);

	m_maxLinks = maxLinks;

	m_links = new CDTGHandler*[m_maxLinks];
	for (unsigned int i = 0U; i < m_maxLinks; i++)
		m_links[i] = NULL;
}

bool CDTGHandler::addNetwork(unsigned int n, const std::string& name, const std::string& address, unsigned int port, const std::string& password)
{
	// n is the number of the [DTG n] section, 1 to 4: DTG=n refers to it
	if (n == 0U || n > DTG_MAX_NETWORKS)
		return false;

	if (name.empty() || name.size() > (LONG_CALLSIGN_LENGTH - 1U) || address.empty() || password.empty())
		return false;

	for (unsigned int i = 0U; i < DTG_MAX_NETWORKS; i++) {
		if (m_names[i] == name) {
			LogError("DTG network name %s is used twice, ignoring the second one", name.c_str());
			return false;
		}
	}

	m_names[n - 1U]     = name;
	m_addresses[n - 1U] = address;
	m_ports[n - 1U]     = port;
	m_passwords[n - 1U] = password;

	return true;
}

void CDTGHandler::setSoftware(const std::string& software)
{
	m_software = software;
}

void CDTGHandler::setGatewayType(GATEWAY_TYPE type)
{
	m_gatewayType = type;
}

void CDTGHandler::setVersionInfo(const std::string& versionInfo)
{
	m_versionInfo = versionInfo;
}

std::string CDTGHandler::findNetwork(const std::string& name)
{
	std::string trimmed = name;
	while (!trimmed.empty() && trimmed.back() == ' ')
		trimmed.pop_back();

	if (trimmed.empty())
		return "";

	for (unsigned int i = 0U; i < DTG_MAX_NETWORKS; i++) {
		if (!m_names[i].empty() && m_names[i] == trimmed)
			return padName(m_names[i]);
	}

	return "";
}

std::string CDTGHandler::getNetwork(unsigned int n)
{
	if (n == 0U || n > DTG_MAX_NETWORKS)
		return "";

	if (m_names[n - 1U].empty())
		return "";

	return padName(m_names[n - 1U]);
}

std::string CDTGHandler::isLinkCommand(const std::string& yourCall)
{
	if (yourCall.size() != LONG_CALLSIGN_LENGTH || yourCall.back() != 'L')
		return "";

	return findNetwork(yourCall.substr(0U, LONG_CALLSIGN_LENGTH - 1U));
}

bool CDTGHandler::link(CRepeaterHandler* handler, const std::string& repeater, const std::string& network)
{
	assert(handler != NULL);

	// One DTG link per module
	unlink(handler);

	unsigned int index = DTG_MAX_NETWORKS;
	for (unsigned int i = 0U; i < DTG_MAX_NETWORKS; i++) {
		if (!m_names[i].empty() && padName(m_names[i]) == network) {
			index = i;
			break;
		}
	}

	if (index == DTG_MAX_NETWORKS) {
		LogError("Unknown DTG network %s", network.c_str());
		return false;
	}

	for (unsigned int i = 0U; i < m_maxLinks; i++) {
		if (m_links[i] == NULL) {
			CDTGHandler* dtg = new CDTGHandler(handler, repeater, index);
			if (!dtg->m_open) {
				LogError("Cannot open a socket for the DTG link of %s", repeater.c_str());
				delete dtg;
				return false;
			}

			m_links[i] = dtg;

			LogInfo("Linking %s to DTG network %s", dtg->m_repeater.c_str(), m_names[index].c_str());
			dtg->sendConnect();
			return true;
		}
	}

	LogError("No space to add a new DTG link, ignoring");
	return false;
}

void CDTGHandler::unlink(CRepeaterHandler* handler)
{
	for (unsigned int i = 0U; i < m_maxLinks; i++) {
		CDTGHandler* dtg = m_links[i];
		if (dtg != NULL && dtg->m_destination == handler && dtg->m_state != DTGS_DISCONNECTING) {
			dtg->unlinkInt();

			// Nothing to tell the server if the login never completed
			if (dtg->m_state != DTGS_DISCONNECTING) {
				delete dtg;
				m_links[i] = NULL;
			}
		}
	}
}

void CDTGHandler::unlink()
{
	for (unsigned int i = 0U; i < m_maxLinks; i++) {
		CDTGHandler* dtg = m_links[i];
		if (dtg != NULL && (dtg->m_state == DTGS_LINKED || dtg->m_state == DTGS_AUTHENTICATING)) {
			LogInfo("Unlinking %s from DTG network %s", dtg->m_repeater.c_str(), m_names[dtg->m_network].c_str());
			dtg->sendSimple(DTG_DISCONNECT);
		}
	}
}

void CDTGHandler::writeHeader(CRepeaterHandler* handler, const CHeaderData& header)
{
	for (unsigned int i = 0U; i < m_maxLinks; i++) {
		if (m_links[i] != NULL && m_links[i]->m_destination == handler)
			m_links[i]->writeHeaderInt(header);
	}
}

void CDTGHandler::writeAMBE(CRepeaterHandler* handler, const CAMBEData& data)
{
	for (unsigned int i = 0U; i < m_maxLinks; i++) {
		if (m_links[i] != NULL && m_links[i]->m_destination == handler)
			m_links[i]->writeAMBEInt(data);
	}
}

void CDTGHandler::process()
{
	for (unsigned int i = 0U; i < m_maxLinks; i++) {
		if (m_links[i] != NULL) {
			bool remove = m_links[i]->processInt();
			if (remove) {
				delete m_links[i];
				m_links[i] = NULL;
			}
		}
	}
}

void CDTGHandler::clock(unsigned int ms)
{
	for (unsigned int i = 0U; i < m_maxLinks; i++) {
		if (m_links[i] != NULL) {
			bool remove = m_links[i]->clockInt(ms);
			if (remove) {
				delete m_links[i];
				m_links[i] = NULL;
			}
		}
	}
}

void CDTGHandler::finalise()
{
	for (unsigned int i = 0U; i < m_maxLinks; i++)
		delete m_links[i];

	delete[] m_links;

	for (unsigned int i = 0U; i < DTG_MAX_NETWORKS; i++) {
		// Don't leave the passwords in memory
		std::fill(m_passwords[i].begin(), m_passwords[i].end(), '\0');
		m_passwords[i].clear();
	}
}

// Returns true when the link has to be removed
bool CDTGHandler::processInt()
{
	unsigned char buffer[DTG_BUFFER_LENGTH];

	for (;;) {
		in_addr address;
		unsigned int port;
		int length = m_socket.read(buffer, DTG_BUFFER_LENGTH, address, port);
		if (length <= 0)
			return false;

		// Only the server, only well formed packets for this module
		if (address.s_addr != m_address.s_addr || port != m_port)
			continue;
		if ((unsigned int)length < DTG_HEADER_LENGTH || ::memcmp(buffer, "DTG", 3U) != 0)
			continue;
		if (::memcmp(buffer + 4U, m_repeater.data(), LONG_CALLSIGN_LENGTH) != 0)
			continue;

		m_inactivityTimer.start();

		unsigned char type = buffer[3U];

		switch (type) {
			case DTG_CHALLENGE:
				if ((unsigned int)length < DTG_HEADER_LENGTH + DTG_NONCE_LENGTH)
					break;
				if (m_state != DTGS_CONNECTING && m_state != DTGS_AUTHENTICATING)
					break;
				sendAuth(buffer + DTG_HEADER_LENGTH);
				m_state = DTGS_AUTHENTICATING;
				break;

			case DTG_ACK:
				if (m_state != DTGS_AUTHENTICATING)
					break;
				LogInfo("DTG link of %s to %s established", m_repeater.c_str(), m_names[m_network].c_str());
				m_state = DTGS_LINKED;
				m_tryTimer.stop();
				m_tryCount = 0U;
				m_pollTimer.start();
				m_info.clear();
				sendInfo();
				m_infoTimer.start();
				m_destination->linkUp(DP_DTG, m_name);
				break;

			case DTG_NAK: {
					if ((unsigned int)length < DTG_HEADER_LENGTH + 1U)
						break;
					if (m_state == DTGS_DISCONNECTING)
						break;

					unsigned char reason = buffer[DTG_HEADER_LENGTH];
					switch (reason) {
						case DTG_NAK_NOT_LOGGED_IN:
							// Session unknown on the server (expired, server restarted): log in again at once
							LogInfo("DTG network %s does not know %s any more, logging in again", m_names[m_network].c_str(), m_repeater.c_str());
							if (m_state == DTGS_LINKED) {
								endRxStream();
								m_pollTimer.stop();
								m_destination->linkFailed(DP_DTG, m_name, true);
							}
							m_tryCount = 0U;
							sendConnect();
							break;

						case DTG_NAK_SERVER_FULL:
							LogInfo("DTG network %s is full or in maintenance, retrying", m_names[m_network].c_str());
							m_state = DTGS_CONNECTING;
							m_tryTimer.start(calcBackoff());
							break;

						default: {
								std::string text;
								if (reason == DTG_NAK_NOT_REGISTERED)
									text = "Not registered";
								else if (reason == DTG_NAK_WRONG_PASSWORD)
									text = "Wrong password";
								else if (reason == DTG_NAK_VERSION)
									text = "Wrong DTG version";
								else
									text = "Link refused";

								LogInfo("DTG link of %s to %s refused: %s", m_repeater.c_str(), m_names[m_network].c_str(), text.c_str());
								endRxStream();
								m_destination->linkRefused(DP_DTG, m_name);
								m_destination->dtgText(text);
								return true;
							}
					}
				}
				break;

			case DTG_POLL:
				break;

			case DTG_DISCONNECT:
				sendSimple(DTG_DISC_ACK);
				LogInfo("DTG network %s has closed the link of %s", m_names[m_network].c_str(), m_repeater.c_str());
				endRxStream();
				if (m_state != DTGS_DISCONNECTING)
					m_destination->linkFailed(DP_DTG, m_name, false);
				return true;

			case DTG_DISC_ACK:
				if (m_state == DTGS_DISCONNECTING)
					return true;
				break;

			case DTG_VOICE:
				if (m_state == DTGS_LINKED && (unsigned int)length >= DTG_VOICE_LENGTH)
					processVoice(buffer);
				break;

			case DTG_TEXT:
				if (m_state == DTGS_LINKED && (unsigned int)length >= DTG_HEADER_LENGTH + DTG_TEXT_LENGTH) {
					std::string text((const char*)(buffer + DTG_HEADER_LENGTH), DTG_TEXT_LENGTH);
					for (char& c : text) {
						if (c < 0x20 || c > 0x7E)
							c = ' ';
					}
					m_destination->dtgText(text);
				}
				break;

			default:
				// Unknown types are ignored (protocol section 4.1)
				break;
		}
	}
}

void CDTGHandler::processVoice(const unsigned char* buffer)
{
	unsigned int streamId = (buffer[12U] << 8) | buffer[13U];
	unsigned char seq     = buffer[14U];
	const unsigned char* header = buffer + 15U;
	const unsigned char* frame  = buffer + 15U + RADIO_HEADER_LENGTH_BYTES;

	if (streamId == 0x00U)
		return;

	bool end = (seq & 0x40U) == 0x40U;

	if (streamId != m_rxStreamId) {
		// The end of a stream we never saw starting
		if (end)
			return;

		// The server must not send overlapping streams; if it does the new one wins
		if (m_rxStreamId != 0x00U)
			endRxStream();

		m_rxStreamId = streamId;
		m_rxId       = CHeaderData::createId();

		// The full header is in every packet, so a lost first packet loses nothing
		m_rxHeader = CHeaderData();
		m_rxHeader.setData(header, RADIO_HEADER_LENGTH_BYTES, false);
		m_rxHeader.setId(m_rxId);

		CHeaderData temp(m_rxHeader);
		m_destination->process(temp, DIR_OUTGOING, AS_DTG);
	} else if ((seq & 0x1FU) == 0x00U) {
		// Send the header every 21 frames (homebrew repeaters only)
		CHeaderData temp(m_rxHeader);
		m_destination->process(temp, DIR_OUTGOING, AS_DUP);
	}

	m_rxSeq = seq & 0x1FU;
	m_rxTimer.start();

	CAMBEData data;
	data.setId(m_rxId);
	data.setSeq(m_rxSeq);
	data.setEnd(end);
	data.setData(frame, DV_FRAME_LENGTH_BYTES);
	m_destination->process(data, DIR_OUTGOING, AS_DTG);

	if (end) {
		m_rxStreamId = 0x00U;
		m_rxId       = 0x00U;
		m_rxTimer.stop();
	}
}

// Close the stream towards the repeater, if one is running
void CDTGHandler::endRxStream()
{
	if (m_rxId == 0x00U)
		return;

	unsigned int seq = m_rxSeq + 1U;
	if (seq >= 21U)
		seq = 0U;

	CAMBEData data;
	data.setData(END_PATTERN_BYTES, DV_FRAME_LENGTH_BYTES);
	data.setSeq(seq);
	data.setEnd(true);
	data.setId(m_rxId);
	m_destination->process(data, DIR_OUTGOING, AS_DTG);

	m_rxStreamId = 0x00U;
	m_rxId       = 0x00U;
	m_rxTimer.stop();
}

// Returns true when the link has to be removed
bool CDTGHandler::clockInt(unsigned int ms)
{
	m_tryTimer.clock(ms);
	m_pollTimer.clock(ms);
	m_inactivityTimer.clock(ms);
	m_infoTimer.clock(ms);
	m_rxTimer.clock(ms);

	// The server stopped sending in the middle of a stream
	if (m_rxTimer.isRunning() && m_rxTimer.hasExpired())
		endRxStream();

	switch (m_state) {
		case DTGS_CONNECTING:
		case DTGS_AUTHENTICATING:
			// No CHALLENGE, or no answer to the AUTH: start again with a new nonce
			if (m_tryTimer.isRunning() && m_tryTimer.hasExpired())
				sendConnect();
			break;

		case DTGS_LINKED:
			if (m_inactivityTimer.isRunning() && m_inactivityTimer.hasExpired()) {
				LogInfo("DTG link of %s to %s has failed (no answer for %u seconds)", m_repeater.c_str(), m_names[m_network].c_str(), DTG_INACTIVITY_SECS);
				endRxStream();
				m_pollTimer.stop();
				m_inactivityTimer.stop();

				bool reconnect = m_destination->linkFailed(DP_DTG, m_name, true);
				if (!reconnect)
					return true;

				m_tryCount = 0U;
				sendConnect();
				break;
			}

			if (m_pollTimer.isRunning() && m_pollTimer.hasExpired()) {
				sendSimple(DTG_POLL);
				m_pollTimer.start();
			}

			if (m_infoTimer.isRunning() && m_infoTimer.hasExpired()) {
				sendInfo();
				m_infoTimer.start();
			}
			break;

		case DTGS_DISCONNECTING:
			if (m_tryTimer.isRunning() && m_tryTimer.hasExpired()) {
				if (m_tryCount >= DTG_DISCONNECT_TRIES)
					return true;

				sendSimple(DTG_DISCONNECT);
				m_tryCount++;
				m_tryTimer.start(1U);
			}
			break;
	}

	return false;
}

void CDTGHandler::writeHeaderInt(const CHeaderData& header)
{
	if (m_state != DTGS_LINKED)
		return;

	// The header goes to the server unchanged: YOUR call and flags included
	CHeaderData temp(header);
	temp.getData(m_txHeader, RADIO_HEADER_LENGTH_BYTES, true);

	m_txId = header.getId();
}

void CDTGHandler::writeAMBEInt(const CAMBEData& data)
{
	// Only the stream whose header was sent (a command like "U" is never forwarded)
	if (m_state != DTGS_LINKED || m_txId == 0x00U || data.getId() != m_txId)
		return;

	unsigned char buffer[DTG_VOICE_LENGTH];
	::memcpy(buffer, "DTG", 3U);
	buffer[3U] = DTG_VOICE;
	::memcpy(buffer + 4U, m_repeater.data(), LONG_CALLSIGN_LENGTH);

	buffer[12U] = (m_txId >> 8) & 0xFFU;
	buffer[13U] = (m_txId >> 0) & 0xFFU;
	if (buffer[12U] == 0x00U && buffer[13U] == 0x00U)
		buffer[13U] = 0x01U;

	bool end = data.isEnd();
	buffer[14U] = (unsigned char)(data.getSeq() | (end ? 0x40U : 0x00U));

	::memcpy(buffer + 15U, m_txHeader, RADIO_HEADER_LENGTH_BYTES);
	data.getData(buffer + 15U + RADIO_HEADER_LENGTH_BYTES, DV_FRAME_LENGTH_BYTES);

	write(buffer, DTG_VOICE_LENGTH);

	if (end)
		m_txId = 0x00U;
}

void CDTGHandler::unlinkInt()
{
	endRxStream();

	m_pollTimer.stop();
	m_inactivityTimer.stop();

	if (m_state == DTGS_LINKED || m_state == DTGS_AUTHENTICATING) {
		LogInfo("Unlinking %s from DTG network %s", m_repeater.c_str(), m_names[m_network].c_str());
		sendSimple(DTG_DISCONNECT);
		m_state    = DTGS_DISCONNECTING;
		m_tryCount = 1U;
		m_tryTimer.start(1U);
	}
}

void CDTGHandler::sendConnect()
{
	// Resolve the address on every attempt, so that a server that moves is found again
	m_address = CUDPReaderWriter::lookup(m_addresses[m_network]);

	m_state = DTGS_CONNECTING;
	m_tryTimer.start(calcBackoff());
	m_inactivityTimer.start();

	if (m_address.s_addr == INADDR_NONE)
		return;

	unsigned char buffer[DTG_HEADER_LENGTH + 1U + DTG_SOFTWARE_LENGTH];
	::memcpy(buffer, "DTG", 3U);
	buffer[3U] = DTG_CONNECT;
	::memcpy(buffer + 4U, m_repeater.data(), LONG_CALLSIGN_LENGTH);
	buffer[12U] = DTG_VERSION;

	::memset(buffer + 13U, ' ', DTG_SOFTWARE_LENGTH);
	for (unsigned int i = 0U; i < m_software.size() && i < DTG_SOFTWARE_LENGTH; i++)
		buffer[13U + i] = m_software.at(i);

	write(buffer, sizeof(buffer));
}

void CDTGHandler::sendAuth(const unsigned char* nonce)
{
	unsigned char message[DTG_NONCE_LENGTH + LONG_CALLSIGN_LENGTH + 4U];
	::memcpy(message, nonce, DTG_NONCE_LENGTH);
	::memcpy(message + DTG_NONCE_LENGTH, m_repeater.data(), LONG_CALLSIGN_LENGTH);
	::memcpy(message + DTG_NONCE_LENGTH + LONG_CALLSIGN_LENGTH, "DTG1", 4U);

	unsigned char buffer[DTG_HEADER_LENGTH + DTG_HMAC_LENGTH];
	::memcpy(buffer, "DTG", 3U);
	buffer[3U] = DTG_AUTH;
	::memcpy(buffer + 4U, m_repeater.data(), LONG_CALLSIGN_LENGTH);

	hmacSHA256(m_passwords[m_network], message, sizeof(message), buffer + DTG_HEADER_LENGTH);

	write(buffer, sizeof(buffer));
}

// Writes text into a fixed width field, padded with spaces and cut if too long.
static void putField(unsigned char* buffer, unsigned int width, const std::string& text)
{
	::memset(buffer, ' ', width);
	for (unsigned int i = 0U; i < width && i < text.size(); i++) {
		unsigned char c = (unsigned char)text.at(i);
		buffer[i] = (c >= 0x20U && c < 0x7FU) ? c : ' ';
	}
}

// A number in a fixed width field, always with a dot as the decimal separator.
static void putNumber(unsigned char* buffer, unsigned int width, const char* format, double value)
{
	char text[32U];
	::snprintf(text, sizeof(text), format, value);
	std::string str(text);
	std::replace(str.begin(), str.end(), ',', '.');
	putField(buffer, width, str);
}

// INFO: the station data of the module, as the gateway publishes them on ircDDB and DCS, sent after
// the login and again whenever they change (the watchdog text is only known after the first poll).
void CDTGHandler::sendInfo()
{
	CDTGStationInfo info;
	m_destination->getDTGInfo(info);

	unsigned char buffer[DTG_INFO_LENGTH];
	::memcpy(buffer, "DTG", 3U);
	buffer[3U] = DTG_INFO;
	::memcpy(buffer + 4U, m_repeater.data(), LONG_CALLSIGN_LENGTH);

	// Station type as in the DCS login
	std::string type;
	switch (m_gatewayType) {
		case GT_HOTSPOT:    type = "HOTSPOT";     break;
		case GT_DONGLE:     type = "DONGLE";      break;
		case GT_SMARTGROUP: type = "Smart Group"; break;
		default:            type = "REPEATER";    break;
	}

	putField(buffer + 12U, 12U, type);
	putField(buffer + 24U, 32U, m_versionInfo);
	putField(buffer + 56U, 32U, info.watchdog);
	putNumber(buffer + 88U, 11U, "%011.5f", info.frequency);
	putNumber(buffer + 99U, 10U, "%+010.5f", info.offset);
	putNumber(buffer + 109U, 6U, "%06.2f", info.range);
	putNumber(buffer + 115U, 6U, "%06.1f", info.agl);
	putNumber(buffer + 121U, 9U, "%+09.5f", info.latitude);
	putNumber(buffer + 130U, 10U, "%+010.5f", info.longitude);
	putField(buffer + 140U, 20U, info.description1);
	putField(buffer + 160U, 20U, info.description2);
	putField(buffer + 180U, 64U, info.url);

	std::string payload((char*)buffer, DTG_INFO_LENGTH);
	if (payload == m_info)
		return;

	if (write(buffer, DTG_INFO_LENGTH))
		m_info = payload;
}

void CDTGHandler::sendSimple(unsigned char type)
{
	unsigned char buffer[DTG_HEADER_LENGTH];
	::memcpy(buffer, "DTG", 3U);
	buffer[3U] = type;
	::memcpy(buffer + 4U, m_repeater.data(), LONG_CALLSIGN_LENGTH);

	write(buffer, DTG_HEADER_LENGTH);
}

bool CDTGHandler::write(const unsigned char* buffer, unsigned int length)
{
	if (m_address.s_addr == INADDR_NONE)
		return false;

	return m_socket.write(buffer, length, m_address, m_port);
}

unsigned int CDTGHandler::calcBackoff()
{
	if (m_tryCount >= 7U) {
		m_tryCount++;
		return 60U;
	}

	unsigned int timeout = 1U;

	for (unsigned int i = 0U; i < m_tryCount; i++)
		timeout *= 2U;

	m_tryCount++;

	if (timeout > 60U)
		return 60U;
	else
		return timeout;
}
