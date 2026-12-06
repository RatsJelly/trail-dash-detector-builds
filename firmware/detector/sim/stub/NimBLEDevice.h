#pragma once
#include <Arduino.h>
#define BLE_ADDR_PUBLIC 0
#define BLE_HS_ADV_F_DISC_GEN 2
#define BLE_HS_ADV_F_BREDR_UNSUP 4
#define BLE_GAP_CONN_MODE_UND 2
#define BLE_HS_IO_NO_INPUT_OUTPUT 3
#define BLE_HS_IO_DISPLAY_ONLY 0
struct NIMBLE_PROPERTY { enum { READ=1, NOTIFY=2, WRITE=4, WRITE_NR=8 }; };
struct NimBLEAddress { uint8_t v[6]={1,2,3,4,0xAB,0x1A}; const uint8_t* getVal() const { return v; } int getType() const { return 0; } };
struct NimBLEConnInfo { uint16_t getConnHandle(){ return 1; } NimBLEAddress getAddress(){ return {}; } NimBLEAddress getIdAddress(){ return {}; } bool isEncrypted(){ return true; } bool isAuthenticated(){ return false; } };
struct NimBLEAttValue { std::string s; const char* data() const { return s.data(); } size_t length() const { return s.size(); } };
struct NimBLEUUID { NimBLEUUID(const char*){} };
struct NimBLECharacteristic;
struct NimBLECharacteristicCallbacks { virtual void onWrite(NimBLECharacteristic*, NimBLEConnInfo&) {} virtual void onSubscribe(NimBLECharacteristic*, NimBLEConnInfo&, uint16_t) {} virtual ~NimBLECharacteristicCallbacks(){} };
struct NimBLECharacteristic { void setCallbacks(NimBLECharacteristicCallbacks*){} std::string simValue; NimBLEAttValue getValue(){ return {simValue}; } void notify(const uint8_t*, size_t, uint16_t = 0xFFFF){} };
struct NimBLEService { NimBLECharacteristic* createCharacteristic(const char*, int, int=0){ return new NimBLECharacteristic; } void start(){} };
struct NimBLEServer;
struct NimBLEServerCallbacks { virtual void onConnect(NimBLEServer*, NimBLEConnInfo&) {} virtual void onDisconnect(NimBLEServer*, NimBLEConnInfo&, int) {} virtual void onAuthenticationComplete(NimBLEConnInfo&) {} virtual uint32_t onPassKeyDisplay() { return 0; } virtual ~NimBLEServerCallbacks(){} };
struct NimBLEServer { void setCallbacks(NimBLEServerCallbacks*, bool){} void advertiseOnDisconnect(bool){} bool start(){ return true; } NimBLEService* createService(const char*){ return new NimBLEService; } uint16_t getPeerMTU(uint16_t){ return 185; } bool disconnect(uint16_t){ return true; } bool updateConnParams(uint16_t,uint16_t,uint16_t,uint16_t,uint16_t){ return true; } };
struct NimBLEAdvertisementData { void setFlags(int){} void setCompleteServices(NimBLEUUID){} void setName(const char*){} };
struct NimBLEAdvertising { bool stop(){ return true; } void setAdvertisementData(NimBLEAdvertisementData){} void setScanResponseData(NimBLEAdvertisementData){} void enableScanResponse(bool){}
  void setConnectableMode(int){} void setMinInterval(int){} void setMaxInterval(int){} void start(){} };
struct NimBLEAdvertisedDevice { std::vector<uint8_t> p; NimBLEAddress a; const std::vector<uint8_t>& getPayload() const { return p; } NimBLEAddress getAddress() const { return a; } int getRSSI() const { return -60; } bool isConnectable() const { return true; } };
struct NimBLEScanCallbacks { virtual void onResult(const NimBLEAdvertisedDevice*) {} virtual ~NimBLEScanCallbacks(){} };
struct NimBLEScan { void setScanCallbacks(NimBLEScanCallbacks*, bool){} void setActiveScan(bool){} void setInterval(int){} void setWindow(int){} void setDuplicateFilter(bool){} void setMaxResults(int){} bool on = false; void start(int,bool,bool){ on = true; } bool stop(){ on = false; return true; } bool isScanning(){ return on; } };
struct NimBLERemoteCharacteristic { template<class F> bool subscribe(bool, F, bool = true){ return true; } bool writeValue(const uint8_t*, size_t, bool = false){ return true; } };   // fw 2.34
struct NimBLERemoteService { NimBLERemoteCharacteristic* getCharacteristic(const char*){ return nullptr; } };
struct NimBLEClient { void setConnectTimeout(uint32_t){} bool connect(const NimBLEAddress&){ return false; } bool isConnected(){ return false; } bool disconnect(){ return true; }
    bool secureConnection(){ return true; } NimBLERemoteService* getService(const char*){ return nullptr; } };
struct NimBLEDevice { static NimBLEClient* createClient(){ return new NimBLEClient; } static void init(const char*){} static void setSecurityAuth(bool, bool, bool){} static void setSecurityIOCap(int){} static void setSecurityPasskey(uint32_t){} static bool startSecurity(uint16_t){ return true; } static bool deleteAllBonds(){ return true; } static NimBLEAddress getAddress(){ return {}; } static void setMTU(int){}
  static NimBLEServer* createServer(){ return new NimBLEServer; } static NimBLEAdvertising* getAdvertising(){ static NimBLEAdvertising a; return &a; }
  static NimBLEScan* getScan(){ static NimBLEScan s; return &s; } };
