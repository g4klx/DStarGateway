/*
 *   Copyright (C) 2010,2011,2012,2014,2026 by Jonathan Naylor G4KLX
 *   Copyright (c) 2021 by Geoffrey Merck F4FXL / KC3FRA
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
#pragma once

#include <string>
#include <vector>

#include "Defs.h"
#include "Config.h"

struct TDaemon {
	bool daemon;
	std::string pidFile;
	std::string user;
};

struct TGeneral {
	GATEWAY_TYPE type;
	std::string callsign;
	std::string address;
	std::string hbAddress;
	unsigned int hbPort;
	std::string icomAddress;
	unsigned int icomPort;
	double latitude;
	double longitude;
	std::string description1;
	std::string description2;
	std::string url; 
	TEXT_LANG language;
	bool voice; // spoken announcements on (Voice=1, the default)
};

struct TRepeater {
	std::string band;
	std::string callsign;
	std::string reflector;
	std::string address;
	unsigned int port;
	HW_TYPE hwType;
	bool reflectorAtStartup;
	RECONNECT reflectorReconnect;
	bool dRatsEnabled;
	double frequency;
	double offset;
	double range;
	double latitude;
	double longitude;
	double agl;
	std::string description1;
	std::string description2;
	std::string url;
	unsigned char band1;
	unsigned char band2;
	unsigned char band3;
	unsigned int dtg;			// DTG network linked at start-up, 1 to 4, 0 = none
};

struct TDTG {
	unsigned int n;				// number of the [DTG n] section
	std::string name;
	std::string address;
	unsigned int port;
	std::string password;
};

struct TircDDB {
	std::string hostname;
	std::string username;
	std::string password;
	bool        isQuadNet;
};

struct Tpaths {
	std::string dataDir;
};

struct THostsFiles {
	std::string  hostFiles;
	std::string  customHostsFiles;
	unsigned int reloadTime;
};

struct TLog {
	unsigned int displayLevel;
	unsigned int mqttLevel;
	bool         logIRCDDBTraffic;
};

struct TMQTT {
	std::string  address;
	unsigned int port;
	unsigned int keepalive;
	bool         authenticate;
	std::string  username;
	std::string  password;
	std::string  name;
};

struct TAPRS {
	bool enabled;
	POSITION_SOURCE m_positionSource;
};

struct TDextra {
	bool         enabled;
	unsigned int maxDongles;
};

struct TDplus {
	bool         enabled;
	std::string  login;
	unsigned int maxDongles;
};

struct TDCS {
	bool enabled;
};

struct TDRats {
	bool enabled;
};

struct TXLX {
	bool enabled;
};

typedef struct {
	bool enabled;
} TRemote;

#ifdef USE_GPSD
struct TGPSD {
	std::string m_address;
	std::string m_port;
};
#endif

struct TAccessControl {
	std::string whiteList;
	std::string blackList;
	std::string restrictList;
};

class CDStarGatewayConfig {
public:
	CDStarGatewayConfig(const std::string& pathname);
	~CDStarGatewayConfig();

	bool load();
	void getGeneral(TGeneral& general) const;
	void getIrcDDB(unsigned int ircddbIndex, TircDDB& ircddb) const;
	unsigned int getIrcDDBCount() const;
	void getRepeater(unsigned int repeaterIndex, TRepeater& repeater) const;
	unsigned int getRepeaterCount() const;
	void getDTG(unsigned int dtgIndex, TDTG& dtg) const;
	unsigned int getDTGCount() const;
	void getLog(TLog& log) const;
	void getMQTT(TMQTT& mqtt) const;
	void getPaths(Tpaths & paths) const;
	void getHostsFiles(THostsFiles& hostsFiles) const;
	void getAPRS(TAPRS& aprs) const;
	void getDExtra(TDextra& dextra) const;
	void getDPlus(TDplus& dplus) const;
	void getDCS(TDCS& dcs) const;
	void getRemote(TRemote& remote) const;
	void getXLX(TXLX& xlx) const;
#ifdef USE_GPSD
	void getGPSD(TGPSD& gpsd) const;
#endif
	void getDaemon(TDaemon& gen) const;
	void getAccessControl(TAccessControl& accessControl) const;
	void getDRats(TDRats& drats) const;

private:
	bool open(CConfig& cfg);
	bool loadGeneral(const CConfig& cfg);
	bool loadIrcDDB(const CConfig& cfg);
	bool loadRepeaters(const CConfig& cfg);
	bool loadDTG(const CConfig& cfg);
	bool loadLog(const CConfig& cfg);
	bool loadMQTT(const CConfig& cfg);
	bool loadPaths(const CConfig& cfg);
	bool loadHostsFiles(const CConfig& cfg);
	bool loadAPRS(const CConfig& cfg);
	bool loadDextra(const CConfig& cfg);
	bool loadDPlus(const CConfig& cfg);
	bool loadDCS(const CConfig& cfg);
	bool loadRemote(const CConfig& cfg);
	bool loadXLX(const CConfig& cfg);
#ifdef USE_GPSD
	bool loadGPSD(const CConfig& cfg);
#endif
	bool loadDaemon(const CConfig& cfg);
	bool loadAccessControl(const CConfig& cfg);
	bool loadDRats(const CConfig& cfg);

	std::string             m_fileName;
	TGeneral                m_general;
	Tpaths                  m_paths;
	THostsFiles             m_hostsFiles;
	TAPRS                   m_aprs;
	TDextra                 m_dextra;
	TDplus                  m_dplus;
	TDCS                    m_dcs;
	TRemote                 m_remote;
	TXLX                    m_xlx;
	TLog                    m_log;
	TMQTT                   m_mqtt;
#ifdef USE_GPSD
	TGPSD                   m_gpsd;
#endif
	TDaemon                 m_daemon;
	TAccessControl          m_accessControl;
	TDRats                  m_drats;

	std::vector<TRepeater*> m_repeaters;
	std::vector<TircDDB*>   m_ircDDB;
	std::vector<TDTG*>      m_dtg;
};
