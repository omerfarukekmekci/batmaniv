#include "inet/common/INETDefs.h"
#include "inet/common/Simsignals.h"
#include "inet/networklayer/ipv4/Ipv4Route.h"

namespace inet {

//
// See RouteChangeMeter.ned. Note that the routing table's "routeChanged" signal
// has the same name as the long-valued routeChanged signal of Batman; only the
// object-valued emissions (from routing tables) are counted here.
//
class RouteChangeMeter : public cSimpleModule, public cListener
{
  protected:
    long added = 0, changed = 0, deleted = 0;

    virtual void initialize() override
    {
        cModule *top = getSimulation()->getSystemModule();
        top->subscribe(routeAddedSignal, this);
        top->subscribe(routeChangedSignal, this);
        top->subscribe(routeDeletedSignal, this);
    }

    // Batman's own long-valued routeChanged signal: not counted here
    virtual void receiveSignal(cComponent *source, simsignal_t id, intval_t value, cObject *details) override {}

    virtual void receiveSignal(cComponent *source, simsignal_t id, cObject *obj, cObject *details) override
    {
        if (dynamic_cast<Ipv4Route *>(obj) == nullptr)
            return;
        if (simTime() < getSimulation()->getWarmupPeriod())
            return;
        if (id == routeAddedSignal)
            added++;
        else if (id == routeChangedSignal)
            changed++;
        else if (id == routeDeletedSignal)
            deleted++;
    }

    virtual void finish() override
    {
        cModule *top = getSimulation()->getSystemModule();
        int numNodes = 0;
        for (cModule::SubmoduleIterator it(top); !it.end(); ++it) {
            cModule *node = *it;
            cModule *ip = node->findModuleByPath(".ipv4.ip");
            if (!ip)
                continue;
            numNodes++;
            long fwd = 0;
            if (cObject *w = ip->findObject("numForwarded", false))
                fwd = std::stol(w->str());
            recordScalar((std::string("numForwarded ") + node->getFullName()).c_str(), fwd);
        }
        double minutes = (simTime() - getSimulation()->getWarmupPeriod()).dbl() / 60.0;
        recordScalar("routeAdded", added);
        recordScalar("routeChanged", changed);
        recordScalar("routeDeleted", deleted);
        recordScalar("numNodes", numNodes);
        if (numNodes > 0 && minutes > 0)
            recordScalar("routeChangesPerNodePerMin", (added + changed + deleted) / (double)numNodes / minutes);
    }

    virtual void handleMessage(cMessage *msg) override { throw cRuntimeError("No messages expected"); }

  public:
    virtual ~RouteChangeMeter()
    {
        if (auto top = getSimulation()->getSystemModule()) {
            top->unsubscribe(routeAddedSignal, this);
            top->unsubscribe(routeChangedSignal, this);
            top->unsubscribe(routeDeletedSignal, this);
        }
    }
};

Define_Module(RouteChangeMeter);

} // namespace inet
