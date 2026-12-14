#include "Batman.h"

#include <algorithm>
#include <sstream>

#include "inet/common/ModuleAccess.h"
#include "inet/common/packet/Packet.h"
#include "inet/linklayer/common/InterfaceTag_m.h"
#include "inet/networklayer/common/HopLimitTag_m.h"
#include "inet/networklayer/common/L3AddressTag_m.h"
#include "inet/networklayer/ipv4/Ipv4InterfaceData.h"
#include "inet/transportlayer/common/L4PortTag_m.h"

namespace inet {

Define_Module(Batman);

static const int TQ_MAX = 255;
enum { KIND_OGM_TIMER = 1, KIND_PURGE_TIMER, KIND_DELAYED_SEND };

simsignal_t Batman::ogmSentSignal = registerSignal("ogmSent");
simsignal_t Batman::ogmForwardedSignal = registerSignal("ogmForwarded");
simsignal_t Batman::ogmReceivedSignal = registerSignal("ogmReceived");
simsignal_t Batman::ogmDroppedSignal = registerSignal("ogmDropped");
simsignal_t Batman::controlBytesSentSignal = registerSignal("controlBytesSent");
simsignal_t Batman::routeChangedSignal = registerSignal("routeChanged");
simsignal_t Batman::originatorCountSignal = registerSignal("originatorCount");

Batman::~Batman()
{
    for (auto m : pendingSends)
        cancelAndDelete(m);
    cancelAndDelete(ogmTimer);
    cancelAndDelete(purgeTimer);
}

// ============================================================================
// Provided: initialization, lifecycle, socket handling
// ============================================================================

void Batman::initialize(int stage)
{
    RoutingProtocolBase::initialize(stage);
    if (stage == INITSTAGE_LOCAL) {
        udpPort = par("udpPort");
        ogmInterval = par("ogmInterval");
        ogmJitterPar = &par("ogmJitter");
        ttl = par("ttl");
        windowSize = par("windowSize");
        tqAverageWindow = par("tqAverageWindow");
        hopPenalty = par("hopPenalty");
        tqHysteresis = par("tqHysteresis");
        originatorTimeout = par("originatorTimeout");
        purgeInterval = par("purgeInterval");
        useAsymmetricPenalty = par("useAsymmetricPenalty");
        if (windowSize < 1 || windowSize > 16384)
            throw cRuntimeError("windowSize must be in 1..16384");

        // parse "a.b.c.d/len a.b.c.d/len ..."
        std::string s = par("hnaPrefixes").stdstringValue();
        std::replace(s.begin(), s.end(), ',', ' ');
        std::istringstream iss(s);
        std::string tok;
        while (iss >> tok) {
            auto slash = tok.find('/');
            if (slash == std::string::npos)
                throw cRuntimeError("Invalid HNA prefix '%s'", tok.c_str());
            ownHna.push_back({Ipv4Address(tok.substr(0, slash).c_str()), std::stoi(tok.substr(slash + 1))});
        }

        interfaceTable.reference(this, "interfaceTableModule", true);
        routingTable.reference(this, "routingTableModule", true);
        ogmTimer = new cMessage("ogmTimer", KIND_OGM_TIMER);
        purgeTimer = new cMessage("purgeTimer", KIND_PURGE_TIMER);
        WATCH(ownSeq);
    }
    else if (stage == INITSTAGE_ROUTER_ID_ASSIGNMENT) {
        interface = interfaceTable->findInterfaceByName(par("interface"));
        if (!interface)
            throw cRuntimeError("Unknown interface '%s'", par("interface").stringValue());
    }
}

void Batman::handleStartOperation(LifecycleOperation *operation)
{
    socket.setOutputGate(gate("socketOut"));
    socket.setCallback(this);
    socket.bind(L3Address(), udpPort);
    socket.setBroadcast(true);
    scheduleAfter(uniform(0, ogmInterval.dbl()), ogmTimer);
    scheduleAfter(purgeInterval, purgeTimer);
}

void Batman::handleStopOperation(LifecycleOperation *operation)
{
    clearState();
    socket.close();
}

void Batman::handleCrashOperation(LifecycleOperation *operation)
{
    clearState();
    socket.destroy();
}

void Batman::clearState()
{
    cancelEvent(ogmTimer);
    cancelEvent(purgeTimer);
    for (auto m : pendingSends)
        cancelAndDelete(m);
    pendingSends.clear();
    for (auto& it : originators)
        removeRoutes(it.second);
    originators.clear();
    echoSeqs.clear();
    emit(originatorCountSignal, 0L);
}

void Batman::handleMessageWhenUp(cMessage *msg)
{
    if (msg == ogmTimer) {
        sendOwnOgm();
        scheduleAfter(ogmInterval, ogmTimer);
    }
    else if (msg == purgeTimer) {
        purgeOriginators();
        scheduleAfter(purgeInterval, purgeTimer);
    }
    else if (msg->getKind() == KIND_DELAYED_SEND) {
        auto holder = check_and_cast<BatmanDelayedSend *>(msg);
        pendingSends.erase(holder);
        Packet *packet = check_and_cast<Packet *>(holder->removeOgmPacket());
        emit(controlBytesSentSignal, (long)(packet->getByteLength() + 28)); // + UDP and IPv4 headers
        socket.send(packet);
        delete holder;
    }
    else
        socket.processMessage(msg);
}

void Batman::socketDataArrived(UdpSocket *sock, Packet *packet)
{
    Ipv4Address sender = packet->getTag<L3AddressInd>()->getSrcAddress().toIpv4();
    int ifId = packet->getTag<InterfaceInd>()->getInterfaceId();
    if (ifId == interface->getInterfaceId()) {
        emit(ogmReceivedSignal, 1L);
        processOgm(packet, sender);
    }
    delete packet;
}

void Batman::socketErrorArrived(UdpSocket *sock, Indication *indication)
{
    EV_WARN << "Ignoring UDP error report " << indication->getName() << endl;
    delete indication;
}

Ipv4Address Batman::getSelfAddress() const
{
    return interface->getProtocolData<Ipv4InterfaceData>()->getIPAddress();
}

// Broadcasts an OGM to one-hop neighbors (IP TTL = 1) after the given delay.
void Batman::sendOgm(const Ptr<BatmanOgm>& ogm, simtime_t delay)
{
    Packet *packet = new Packet("BatmanOgm", ogm);
    packet->addTag<InterfaceReq>()->setInterfaceId(interface->getInterfaceId());
    packet->addTag<HopLimitReq>()->setHopLimit(1);
    packet->addTag<L3AddressReq>()->setDestAddress(Ipv4Address::ALLONES_ADDRESS);
    packet->addTag<L4PortReq>()->setDestPort(udpPort);
    auto holder = new BatmanDelayedSend("ogmSend", KIND_DELAYED_SEND);
    holder->setOgmPacket(packet);
    pendingSends.insert(holder);
    scheduleAfter(delay, holder);
}

void Batman::finish()
{
    recordScalar("finalOriginatorCount", (double)originators.size());
}

// ============================================================================
// Protocol logic: YOUR CODE GOES HERE
// Keep the method signatures. Add members to Batman.h as needed.
// ============================================================================

// Q1.1: build and broadcast the node's own OGM (use sendOgm()).
void Batman::sendOwnOgm()
{
    // TODO
}

// Q1.3: TQ_local toward a direct neighbor from RQ and EQ (Q2.2: asymmetric penalty).
int Batman::computeLocalTq(const Ipv4Address& neighbor)
{
    // TODO
    return 0;
}

// Q1.3: path TQ of one (originator, neighbor) pair, averaged over the
// tqAverageWindow sequence numbers before the newest one (missing = 0).
int Batman::averageTq(const OriginatorEntry& orig, const NeighborEntry& neigh) const
{
    // TODO
    return 0;
}

// Q1.2: receive rules, window update, path TQ, route update, rebroadcast.
// Emit ogmDropped with the rule number whenever an OGM is dropped.
void Batman::processOgm(Packet *packet, const Ipv4Address& sender)
{
    const auto& ogm = packet->peekAtFront<BatmanOgm>();
    // TODO
}

// Q1.4: select the best next hop (with hysteresis) and install/replace the /32 route.
void Batman::updateRoute(const Ipv4Address& origAddr, OriginatorEntry& orig)
{
    // TODO
}

// Q1.4: remove all routes (host route and HNA routes) of an originator.
void Batman::removeRoutes(OriginatorEntry& orig)
{
    // TODO
}

// Q1.4: called every purgeInterval; drop originators and neighbors not heard
// for originatorTimeout.
void Batman::purgeOriginators()
{
    // TODO
}

// Q2.1: install one network route per announced prefix of this originator.
void Batman::installHnaRoutes(OriginatorEntry& orig)
{
    // TODO
}

} // namespace inet
