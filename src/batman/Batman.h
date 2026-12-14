#ifndef __BATMAN_HW_BATMAN_H
#define __BATMAN_HW_BATMAN_H

#include <algorithm>
#include <map>
#include <set>
#include <vector>

#include "inet/common/ModuleRefByPar.h"
#include "inet/networklayer/contract/IInterfaceTable.h"
#include "inet/networklayer/ipv4/IIpv4RoutingTable.h"
#include "inet/networklayer/ipv4/Ipv4Route.h"
#include "inet/routing/base/RoutingProtocolBase.h"
#include "inet/transportlayer/contract/udp/UdpSocket.h"
#include "BatmanPacket_m.h"

namespace inet {

class Batman : public RoutingProtocolBase, public UdpSocket::ICallback
{
  protected:
    // ---- per (originator, neighbor) state ----
    struct NeighborEntry {
        std::map<uint16_t, int> tqBySeq;   // seqNum -> path TQ received via this neighbor
        simtime_t lastSeen;
    };

    // ---- per originator state ----
    struct OriginatorEntry {
        bool hasSeq = false;
        uint16_t curSeq = 0;               // newest seqNum seen from this originator
        simtime_t lastSeen;
        std::map<Ipv4Address, NeighborEntry> neighbors;
        std::set<uint16_t> rebroadcastSeqs;
        Ipv4Address bestNextHop;           // unspecified = no route
        int bestTq = 0;
        Ipv4Route *route = nullptr;
        std::vector<std::pair<Ipv4Address, int>> hna;   // announced prefixes
        std::vector<Ipv4Route *> hnaRoutes;
    };

    // parameters
    int udpPort = 4305;
    simtime_t ogmInterval;
    cPar *ogmJitterPar = nullptr;
    int ttl = 50;
    int windowSize = 64;
    int tqAverageWindow = 16;
    int hopPenalty = 15;
    int tqHysteresis = 20;
    simtime_t originatorTimeout;
    simtime_t purgeInterval;
    bool useAsymmetricPenalty = false;
    std::vector<std::pair<Ipv4Address, int>> ownHna;

    // environment
    ModuleRefByPar<IInterfaceTable> interfaceTable;
    ModuleRefByPar<IIpv4RoutingTable> routingTable;
    NetworkInterface *interface = nullptr;
    UdpSocket socket;
    cMessage *ogmTimer = nullptr;
    cMessage *purgeTimer = nullptr;
    std::set<cMessage *> pendingSends;

    // protocol state
    uint16_t ownSeq = 0;
    std::map<Ipv4Address, std::set<uint16_t>> echoSeqs;  // own seqNums echoed back by each neighbor
    std::map<Ipv4Address, OriginatorEntry> originators;
    std::map<Ipv4Address, cStdDev> localTqStats;   // TQ_local samples (every purgeInterval, after 20 s), for the report

    // signals
    static simsignal_t ogmSentSignal;
    static simsignal_t ogmForwardedSignal;
    static simsignal_t ogmReceivedSignal;
    static simsignal_t ogmDroppedSignal;
    static simsignal_t controlBytesSentSignal;
    static simsignal_t routeChangedSignal;
    static simsignal_t originatorCountSignal;

  protected:
    virtual int numInitStages() const override { return NUM_INIT_STAGES; }
    virtual void initialize(int stage) override;
    virtual void handleMessageWhenUp(cMessage *msg) override;
    virtual void finish() override;

    // lifecycle (provided)
    virtual void handleStartOperation(LifecycleOperation *operation) override;
    virtual void handleStopOperation(LifecycleOperation *operation) override;
    virtual void handleCrashOperation(LifecycleOperation *operation) override;
    virtual void clearState();

    // UDP socket callbacks (provided)
    virtual void socketDataArrived(UdpSocket *socket, Packet *packet) override;
    virtual void socketErrorArrived(UdpSocket *socket, Indication *indication) override;
    virtual void socketClosed(UdpSocket *socket) override {}

    // helpers (provided)
    Ipv4Address getSelfAddress() const;
    void sendOgm(const Ptr<BatmanOgm>& ogm, simtime_t delay);
    static bool seqNewer(uint16_t a, uint16_t b) { return (int16_t)(a - b) > 0; }
    bool inWindow(uint16_t seq, uint16_t cur) const { int d = (int16_t)(cur - seq); return d >= 0 && d < windowSize; }

    // ---- protocol logic (students implement) ----
    virtual void sendOwnOgm();                                                 // Q1.1
    virtual void processOgm(Packet *packet, const Ipv4Address& sender);        // Q1.2
    virtual int computeLocalTq(const Ipv4Address& neighbor);                   // Q1.3, Q2.2
    virtual int averageTq(const OriginatorEntry& orig, const NeighborEntry& neigh) const;  // Q1.3
    virtual void updateRoute(const Ipv4Address& origAddr, OriginatorEntry& orig);         // Q1.4
    virtual void removeRoutes(OriginatorEntry& orig);                                     // Q1.4
    virtual void purgeOriginators();                                                      // Q1.4
    virtual void installHnaRoutes(OriginatorEntry& orig);                                 // Q2.1

    // ---- additional helpers ----
    int keepSpan() const { return std::max(windowSize, tqAverageWindow + 1); }
    bool inKeepSpan(uint16_t seq, uint16_t cur) const { int d = (int16_t)(cur - seq); return d >= 0 && d < keepSpan(); }
    int receiveCount(const Ipv4Address& neighbor) const;   // RQ count: neighbor's own OGMs received directly
    int echoCount(const Ipv4Address& neighbor) const;      // EQ count: own OGMs echoed back by the neighbor
    void pruneOriginator(OriginatorEntry& orig);
    void dropOgm(int rule) { emit(ogmDroppedSignal, (long)rule); }

  public:
    virtual ~Batman();
};

} // namespace inet

#endif
