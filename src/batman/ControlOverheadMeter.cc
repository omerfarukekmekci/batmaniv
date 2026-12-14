#include "inet/common/INETDefs.h"
#include "inet/common/ProtocolTag_m.h"
#include "inet/common/Simsignals.h"
#include "inet/common/packet/Packet.h"
#include "inet/networklayer/ipv4/Ipv4.h"
#include "inet/transportlayer/udp/UdpHeader_m.h"

namespace inet {

class ControlOverheadMeter : public cSimpleModule, public cListener
{
  protected:
    simsignal_t bytesSignal = registerSignal("routingControlBytes");
    simsignal_t packetsSignal = registerSignal("routingControlPackets");

    virtual void initialize() override
    {
        getSimulation()->getSystemModule()->subscribe(packetReceivedFromUpperSignal, this);
    }

    virtual void receiveSignal(cComponent *source, simsignal_t id, cObject *obj, cObject *details) override
    {
        if (dynamic_cast<Ipv4 *>(source) == nullptr)
            return;
        auto packet = check_and_cast<Packet *>(obj);
        auto tag = packet->findTag<PacketProtocolTag>();
        if (!tag)
            return;
        long bytes = -1;
        if (tag->getProtocol() == &Protocol::udp) {
            const auto& udp = packet->peekAtFront<UdpHeader>();
            int port = udp->getDestinationPort();
            if (port == 4305 || port == 654)
                bytes = packet->getByteLength() + 20;
        }
        else if (tag->getProtocol() == &Protocol::manet)
            bytes = packet->getByteLength() + 20;
        if (bytes >= 0) {
            emit(bytesSignal, bytes);
            emit(packetsSignal, 1L);
        }
    }

    virtual void handleMessage(cMessage *msg) override { throw cRuntimeError("No messages expected"); }

  public:
    virtual ~ControlOverheadMeter()
    {
        if (getSimulation()->getSystemModule())
            getSimulation()->getSystemModule()->unsubscribe(packetReceivedFromUpperSignal, this);
    }
};

Define_Module(ControlOverheadMeter);

} // namespace inet
