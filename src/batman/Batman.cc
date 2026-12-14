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
    for (const auto& s : localTqStats) {
        recordScalar(("localTqMean " + s.first.str()).c_str(), s.second.getMean());
        recordScalar(("localTqSamples " + s.first.str()).c_str(), s.second.getCount());
    }

    // per-neighbor link quality and per-originator route, for the report
    for (const auto& it : originators) {
        const Ipv4Address& a = it.first;
        const OriginatorEntry& o = it.second;
        if (receiveCount(a) > 0 || echoCount(a) > 0) {   // direct neighbor
            std::string n = a.str();
            recordScalar(("localTq " + n).c_str(), computeLocalTq(a));
            recordScalar(("rqCount " + n).c_str(), receiveCount(a));
            recordScalar(("eqCount " + n).c_str(), echoCount(a));
        }
        for (const auto& n : o.neighbors)
            recordScalar(("avgTq " + a.str() + " via " + n.first.str()).c_str(), averageTq(o, n.second));
        if (!o.bestNextHop.isUnspecified()) {
            recordScalar(("route " + a.str() + " nextHop lastOctet").c_str(), (double)(o.bestNextHop.getInt() & 0xff));
            recordScalar(("route " + a.str() + " tq").c_str(), o.bestTq);
        }
        for (auto r : o.hnaRoutes)
            recordScalar(("hnaRoute " + r->getDestination().str() + "/" + std::to_string(r->getNetmask().getNetmaskLength())
                          + " via " + r->getGateway().str() + " announcedBy " + a.str()).c_str(), 1);
    }
}

// ============================================================================
// Protocol logic: YOUR CODE GOES HERE
// Keep the method signatures. Add members to Batman.h as needed.
// ============================================================================

// ---------------------------------------------------------------------------
// Q1.1: own OGM
// ---------------------------------------------------------------------------
void Batman::sendOwnOgm()
{
    Ipv4Address self = getSelfAddress();
    auto ogm = makeShared<BatmanOgm>();
    ogm->setVersion(4);
    ogm->setOriginator(self);
    ogm->setPrevSender(self);
    ogm->setTtl(ttl);
    ogm->setSeqNum(ownSeq);
    ogm->setTq(TQ_MAX);

    // Q2.1: Host Network Announcement, 5 bytes per entry
    if (!ownHna.empty()) {
        size_t n = ownHna.size();
        ogm->setHnaPrefixArraySize(n);
        ogm->setHnaPrefixLengthArraySize(n);
        for (size_t i = 0; i < n; i++) {
            ogm->setHnaPrefix(i, ownHna[i].first);
            ogm->setHnaPrefixLength(i, (uint8_t)ownHna[i].second);
        }
        ogm->setChunkLength(B(20 + 5 * (int)n));
    }

    sendOgm(ogm, uniform(0, ogmJitterPar->doubleValue()));
    emit(ogmSentSignal, 1L);
    ownSeq++;   // 16-bit, wraps around

    // forget echoes that fell out of the window; echoCount() skips the newest own
    // OGM, so its window reaches one sequence number further back
    for (auto it = echoSeqs.begin(); it != echoSeqs.end();) {
        auto& seqs = it->second;
        for (auto s = seqs.begin(); s != seqs.end();) {
            if (seqNewer((uint16_t)(ownSeq - 1 - windowSize), *s))
                s = seqs.erase(s);
            else
                ++s;
        }
        if (seqs.empty())
            it = echoSeqs.erase(it);
        else
            ++it;
    }
}

// ---------------------------------------------------------------------------
// Q1.3: link quality
// ---------------------------------------------------------------------------

// RQ count: how many of the neighbor's own OGMs (its last windowSize sequence
// numbers) arrived directly from the neighbor.
int Batman::receiveCount(const Ipv4Address& neighbor) const
{
    auto oit = originators.find(neighbor);
    if (oit == originators.end() || !oit->second.hasSeq)
        return 0;
    auto nit = oit->second.neighbors.find(neighbor);
    if (nit == oit->second.neighbors.end())
        return 0;
    int count = 0;
    for (const auto& e : nit->second.tqBySeq)
        if (inWindow(e.first, oit->second.curSeq))
            count++;
    return count;
}

// EQ count: how many of our own last windowSize OGMs the neighbor echoed back.
// The newest own OGM is skipped because its echo may still be on the way.
int Batman::echoCount(const Ipv4Address& neighbor) const
{
    auto it = echoSeqs.find(neighbor);
    if (it == echoSeqs.end())
        return 0;
    uint16_t cur = (uint16_t)(ownSeq - 2);
    int count = 0;
    for (uint16_t s : it->second)
        if (inWindow(s, cur))
            count++;
    return count;
}

int Batman::computeLocalTq(const Ipv4Address& neighbor)
{
    int rq = receiveCount(neighbor);
    if (rq == 0)
        return 0;
    int eq = echoCount(neighbor);
    // TQ = EQ / RQ, limited to 1, on the 0..255 scale
    int tq = std::min(TQ_MAX, eq * TQ_MAX / rq);

    // Q2.2: asymmetric link penalty
    if (useAsymmetricPenalty) {
        int64_t W = windowSize;
        int64_t miss = W - std::min<int64_t>(rq, W);
        int64_t tqAsym = TQ_MAX - (TQ_MAX * miss * miss * miss) / (W * W * W);
        tq = (int)(tq * tqAsym / TQ_MAX);
    }
    return tq;
}

// Path TQ via one neighbor: average over the tqAverageWindow sequence numbers
// before the newest one; a missing sequence number counts as 0.
int Batman::averageTq(const OriginatorEntry& orig, const NeighborEntry& neigh) const
{
    if (!orig.hasSeq || tqAverageWindow <= 0)
        return 0;
    int sum = 0;
    for (int k = 1; k <= tqAverageWindow; k++) {
        auto it = neigh.tqBySeq.find((uint16_t)(orig.curSeq - k));
        if (it != neigh.tqBySeq.end())
            sum += it->second;
    }
    return sum / tqAverageWindow;
}

// Drops per-sequence state that is too old to matter.
void Batman::pruneOriginator(OriginatorEntry& orig)
{
    for (auto& n : orig.neighbors) {
        auto& m = n.second.tqBySeq;
        for (auto it = m.begin(); it != m.end();) {
            if (!inKeepSpan(it->first, orig.curSeq))
                it = m.erase(it);
            else
                ++it;
        }
    }
    for (auto it = orig.rebroadcastSeqs.begin(); it != orig.rebroadcastSeqs.end();) {
        if (!inKeepSpan(*it, orig.curSeq))
            it = orig.rebroadcastSeqs.erase(it);
        else
            ++it;
    }
}

// ---------------------------------------------------------------------------
// Q1.2: receive and forward
// ---------------------------------------------------------------------------
void Batman::processOgm(Packet *packet, const Ipv4Address& sender)
{
    const auto& ogm = packet->peekAtFront<BatmanOgm>();
    Ipv4Address self = getSelfAddress();
    Ipv4Address origAddr = ogm->getOriginator();
    uint16_t seq = ogm->getSeqNum();

    // rule 1: wrong version, or our own transmission
    if (ogm->getVersion() != 4 || sender == self) {
        dropOgm(1);
        return;
    }
    // rule 2: our own OGM coming back; count the echo first
    if (origAddr == self) {
        if (ogm->getDirectLink() && ogm->getPrevSender() == self) {
            if (inWindow(seq, (uint16_t)(ownSeq - 1)))
                echoSeqs[sender].insert(seq);
        }
        dropOgm(2);
        return;
    }
    // rule 3: we already forwarded this OGM
    if (ogm->getPrevSender() == self) {
        dropOgm(3);
        return;
    }
    // rule 4: too old, or duplicate from the same neighbor
    auto oit = originators.find(origAddr);
    if (oit != originators.end()) {
        const OriginatorEntry& o = oit->second;
        if (o.hasSeq && !seqNewer(seq, o.curSeq) && !inWindow(seq, o.curSeq)) {
            dropOgm(4);
            return;
        }
        auto nit = o.neighbors.find(sender);
        if (nit != o.neighbors.end() && nit->second.tqBySeq.count(seq)) {
            dropOgm(4);
            return;
        }
    }

    // accepted: update the window
    bool newOriginator = (oit == originators.end());
    OriginatorEntry& orig = originators[origAddr];
    if (newOriginator)
        emit(originatorCountSignal, (long)originators.size());
    if (!orig.hasSeq || seqNewer(seq, orig.curSeq)) {
        orig.curSeq = seq;
        orig.hasSeq = true;
    }
    orig.lastSeen = simTime();
    NeighborEntry& neigh = orig.neighbors[sender];
    neigh.lastSeen = simTime();
    neigh.tqBySeq[seq] = 0;     // counts for RQ already if sender == originator
    pruneOriginator(orig);

    // path TQ of this copy
    int localTq = computeLocalTq(sender);
    int tqPath = ogm->getTq() * localTq / TQ_MAX;
    neigh.tqBySeq[seq] = tqPath;

    // Q2.1: announced networks
    std::vector<std::pair<Ipv4Address, int>> hna;
    for (size_t i = 0; i < ogm->getHnaPrefixArraySize(); i++) {
        int len = i < ogm->getHnaPrefixLengthArraySize() ? ogm->getHnaPrefixLength(i) : 32;
        hna.push_back({ogm->getHnaPrefix(i), len});
    }
    bool hnaChanged = (hna != orig.hna);
    if (hnaChanged)
        orig.hna = hna;

    // route selection
    Ipv4Address oldHop = orig.bestNextHop;
    updateRoute(origAddr, orig);
    if (hnaChanged && orig.bestNextHop == oldHop)
        installHnaRoutes(orig);    // next hop unchanged, so updateRoute did not do it

    // rebroadcast
    bool fromOriginator = (sender == origAddr);
    bool viaBestHop = (sender == orig.bestNextHop);
    if (ogm->getTtl() > 1 && (fromOriginator || viaBestHop)) {
        // a copy from the best next hop is forwarded once per sequence number;
        // the direct copy is always forwarded, the originator needs it as echo
        if (fromOriginator || !orig.rebroadcastSeqs.count(seq)) {
            orig.rebroadcastSeqs.insert(seq);
            int tqFwd = tqPath * (TQ_MAX - hopPenalty) / TQ_MAX;
            auto copy = makeShared<BatmanOgm>(*ogm);
            copy->setPrevSender(sender);
            copy->setTq((uint8_t)tqFwd);
            copy->setTtl(ogm->getTtl() - 1);
            copy->setDirectLink(fromOriginator);
            sendOgm(copy, uniform(0, ogmJitterPar->doubleValue()));
            emit(ogmForwardedSignal, 1L);
        }
    }
}

// ---------------------------------------------------------------------------
// Q1.4: routing table
// ---------------------------------------------------------------------------
void Batman::updateRoute(const Ipv4Address& origAddr, OriginatorEntry& orig)
{
    // best candidate
    Ipv4Address best;
    int bestAvg = -1;
    for (const auto& n : orig.neighbors) {
        int avg = averageTq(orig, n.second);
        if (avg > bestAvg) {
            bestAvg = avg;
            best = n.first;
        }
    }
    // current next hop
    int curAvg = -1;
    if (!orig.bestNextHop.isUnspecified()) {
        auto it = orig.neighbors.find(orig.bestNextHop);
        if (it != orig.neighbors.end())
            curAvg = averageTq(orig, it->second);
    }

    Ipv4Address newHop = orig.bestNextHop;
    if (curAvg < 0)     // no route yet, or the next hop was purged
        newHop = bestAvg > 0 ? best : Ipv4Address::UNSPECIFIED_ADDRESS;
    else if (best != orig.bestNextHop && bestAvg >= curAvg + tqHysteresis)
        newHop = best;  // switch only if the gain is large enough

    if (newHop.isUnspecified()) {
        if (orig.route != nullptr || !orig.hnaRoutes.empty())
            removeRoutes(orig);
        orig.bestNextHop = Ipv4Address::UNSPECIFIED_ADDRESS;
        orig.bestTq = 0;
        return;
    }

    orig.bestTq = (newHop == best) ? bestAvg : curAvg;
    if (orig.route == nullptr) {
        auto route = new Ipv4Route();
        route->setDestination(origAddr);
        route->setNetmask(Ipv4Address::ALLONES_ADDRESS);
        route->setGateway(newHop);
        route->setInterface(interface);
        route->setSourceType(IRoute::MANET);
        route->setSource(this);
        routingTable->addRoute(route);
        orig.route = route;
        orig.bestNextHop = newHop;
        emit(routeChangedSignal, 0L);
        EV_INFO << "BATMAN: route to " << origAddr << " via " << newHop << " (TQ " << orig.bestTq << ")\n";
        installHnaRoutes(orig);
    }
    else if (newHop != orig.bestNextHop) {
        EV_INFO << "BATMAN: route to " << origAddr << " changed " << orig.bestNextHop << " -> " << newHop
                << " (TQ " << orig.bestTq << ")\n";
        orig.route->setGateway(newHop);
        orig.bestNextHop = newHop;
        emit(routeChangedSignal, 1L);
        installHnaRoutes(orig);
    }
}

void Batman::removeRoutes(OriginatorEntry& orig)
{
    if (orig.route != nullptr) {
        routingTable->deleteRoute(orig.route);   // no-op if already gone
        orig.route = nullptr;
        emit(routeChangedSignal, 2L);
    }
    for (auto r : orig.hnaRoutes)
        routingTable->deleteRoute(r);
    orig.hnaRoutes.clear();
    orig.bestNextHop = Ipv4Address::UNSPECIFIED_ADDRESS;
    orig.bestTq = 0;
}

void Batman::purgeOriginators()
{
    simtime_t now = simTime();
    bool countChanged = false;
    for (auto it = originators.begin(); it != originators.end();) {
        OriginatorEntry& orig = it->second;
        bool hopLost = false;
        for (auto nit = orig.neighbors.begin(); nit != orig.neighbors.end();) {
            if (now - nit->second.lastSeen > originatorTimeout) {
                if (nit->first == orig.bestNextHop)
                    hopLost = true;
                nit = orig.neighbors.erase(nit);
            }
            else
                ++nit;
        }
        if (now - orig.lastSeen > originatorTimeout || orig.neighbors.empty()) {
            EV_INFO << "BATMAN: originator " << it->first << " timed out\n";
            removeRoutes(orig);
            it = originators.erase(it);
            countChanged = true;
            continue;
        }
        if (hopLost)
            updateRoute(it->first, orig);   // pick another neighbor or remove
        ++it;
    }
    if (countChanged)
        emit(originatorCountSignal, (long)originators.size());

    // TQ_local samples of direct neighbors, for the report
    if (now >= 20) {
        for (const auto& it : originators)
            if (it.second.neighbors.count(it.first) || echoSeqs.count(it.first))
                localTqStats[it.first].collect(computeLocalTq(it.first));
    }
}

// ---------------------------------------------------------------------------
// Q2.1: one network route per announced prefix, through the best next hop
// ---------------------------------------------------------------------------
void Batman::installHnaRoutes(OriginatorEntry& orig)
{
    for (auto r : orig.hnaRoutes)
        routingTable->deleteRoute(r);
    orig.hnaRoutes.clear();
    if (orig.bestNextHop.isUnspecified())
        return;
    for (const auto& p : orig.hna) {
        bool own = false;
        for (const auto& o : ownHna)
            if (o == p)
                own = true;
        if (own)
            continue;   // we announce it ourselves
        auto route = new Ipv4Route();
        route->setDestination(p.first);
        route->setNetmask(Ipv4Address::makeNetmask(p.second));
        route->setGateway(orig.bestNextHop);
        route->setInterface(interface);
        route->setSourceType(IRoute::MANET);
        route->setSource(this);
        routingTable->addRoute(route);
        orig.hnaRoutes.push_back(route);
    }
}

} // namespace inet
