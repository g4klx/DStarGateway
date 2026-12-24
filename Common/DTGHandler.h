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

// DTG - D-Star TalkGroup link, protocol version 1 (see DTG.md).
//
// A DTG network is not a reflector: it is declared in the [DTG n] sections of the
// configuration and a module links to it by name ("<name>L" or DTG=n at start-up).
// Each linked module has its own UDP socket, login, keepalive and source port.

#pragma once

#include <netinet/in.h>
#include <string>

#include "UDPReaderWriter.h"
#include "DStarDefines.h"
#include "HeaderData.h"
#include "AMBEData.h"
#include "Timer.h"
#include "Defs.h"

class CRepeaterHandler;

const unsigned int DTG_MAX_NETWORKS = 4U;
const unsigned int DTG_DEFAULT_PORT = 30071U;

// What the gateway knows about a module: the same data it publishes on ircDDB (QTH, QRG and the
// watchdog text: the poll text of a homebrew repeater, "icom_rp2c" for an Icom one), sent to the
// server in the INFO packet.
struct CDTGStationInfo {
	std::string watchdog;
	double      frequency;		// MHz
	double      offset;			// MHz
	double      range;			// km
	double      agl;			// m
	double      latitude;
	double      longitude;
	std::string description1;
	std::string description2;
	std::string url;
};

enum DTG_STATE {
	DTGS_CONNECTING,		// CONNECT sent, waiting for CHALLENGE
	DTGS_AUTHENTICATING,	// AUTH sent, waiting for ACK or NAK
	DTGS_LINKED,
	DTGS_DISCONNECTING		// DISCONNECT sent, waiting for DISCONNECT ACK
};

class CDTGHandler {
public:
	static void initialise(unsigned int maxLinks);

	static bool addNetwork(unsigned int n, const std::string& name, const std::string& address, unsigned int port, const std::string& password);
	static void setSoftware(const std::string& software);
	static void setGatewayType(GATEWAY_TYPE type);
	static void setVersionInfo(const std::string& versionInfo);

	// The network name as used in m_linkRepeater: the name padded with spaces to 8 characters.
	// Empty when there is no network with that name, or with that index (1 to 4).
	static std::string findNetwork(const std::string& name);
	static std::string getNetwork(unsigned int n);

	// YOUR call "NAME   L": the network it links to, or empty if it is not a DTG link command.
	static std::string isLinkCommand(const std::string& yourCall);

	static bool link(CRepeaterHandler* handler, const std::string& repeater, const std::string& network);
	static void unlink(CRepeaterHandler* handler);
	static void unlink();

	// Traffic from the radio, unchanged (YOUR call and flags included).
	static void writeHeader(CRepeaterHandler* handler, const CHeaderData& header);
	static void writeAMBE(CRepeaterHandler* handler, const CAMBEData& data);

	static void process();
	static void clock(unsigned int ms);

	static void finalise();

protected:
	CDTGHandler(CRepeaterHandler* handler, const std::string& repeater, unsigned int network);
	~CDTGHandler();

	bool processInt();
	bool clockInt(unsigned int ms);

	void writeHeaderInt(const CHeaderData& header);
	void writeAMBEInt(const CAMBEData& data);

	void unlinkInt();

private:
	static unsigned int  m_maxLinks;
	static CDTGHandler** m_links;

	static std::string   m_names[DTG_MAX_NETWORKS];
	static std::string   m_addresses[DTG_MAX_NETWORKS];
	static unsigned int  m_ports[DTG_MAX_NETWORKS];
	static std::string   m_passwords[DTG_MAX_NETWORKS];
	static std::string   m_software;
	static GATEWAY_TYPE  m_gatewayType;
	static std::string   m_versionInfo;

	CRepeaterHandler* m_destination;
	std::string       m_repeater;		// module callsign, 8 characters
	unsigned int      m_network;		// index into the network tables
	std::string       m_name;			// network name, padded to 8 characters
	CUDPReaderWriter  m_socket;
	bool              m_open;
	in_addr           m_address;
	unsigned int      m_port;
	DTG_STATE         m_state;
	CTimer            m_tryTimer;
	unsigned int      m_tryCount;
	CTimer            m_pollTimer;
	CTimer            m_inactivityTimer;
	CTimer            m_infoTimer;
	std::string       m_info;			// payload of the last INFO sent, empty = none since the login

	// Radio to network
	unsigned int      m_txId;
	unsigned char     m_txHeader[RADIO_HEADER_LENGTH_BYTES];

	// Network to radio
	unsigned int      m_rxStreamId;		// stream id chosen by the server
	unsigned int      m_rxId;			// local id of the stream towards the repeater
	unsigned int      m_rxSeq;
	CHeaderData       m_rxHeader;
	CTimer            m_rxTimer;

	void sendConnect();
	void sendAuth(const unsigned char* nonce);
	void sendSimple(unsigned char type);
	void sendInfo();
	bool write(const unsigned char* buffer, unsigned int length);

	void processVoice(const unsigned char* buffer);
	void endRxStream();

	unsigned int calcBackoff();
};
