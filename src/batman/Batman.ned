package batman_hw.batman;

import inet.common.SimpleModule;
import inet.applications.contract.IApp;

//
// B.A.T.M.A.N. IV routing daemon (layer 3, batmand-style).
// OGMs are sent as UDP broadcasts; routes are installed in the IPv4 routing table.
//
simple Batman extends SimpleModule like IApp
{
    parameters:
        @class(inet::Batman);
        @display("i=block/routing");
        string interfaceTableModule = default("^.interfaceTable");
        string routingTableModule = default("^.ipv4.routingTable");
        string interface = default("wlan0");
        int udpPort = default(4305);
        double ogmInterval @unit(s) = default(1s);
        double ogmJitter @unit(s) = default(100ms);
        int ttl = default(50);
        int windowSize = default(64);            // sliding window for RQ / EQ (sequence numbers)
        int tqAverageWindow = default(16);       // path TQ: average over the N sequence numbers before the newest one
        int hopPenalty = default(15);            // on the 0..255 TQ scale
        int tqHysteresis = default(20);          // on the 0..255 TQ scale
        double originatorTimeout @unit(s) = default(10s);
        double purgeInterval @unit(s) = default(1s);
        bool useAsymmetricPenalty = default(false);   // Q2.2
        string hnaPrefixes = default("");             // Q2.1, e.g. "10.1.0.0/24"

        @signal[ogmSent](type=long);
        @signal[ogmForwarded](type=long);
        @signal[ogmReceived](type=long);
        @signal[ogmDropped](type=long);          // value = rule number in Q1.2
        @signal[controlBytesSent](type=long);
        @signal[routeChanged](type=long);        // 0 = add, 1 = change, 2 = remove
        @signal[originatorCount](type=long);
        @statistic[ogmSent](record=count);
        @statistic[ogmForwarded](record=count);
        @statistic[ogmReceived](record=count);
        @statistic[ogmDropped](record=count,histogram);
        @statistic[controlBytesSent](record=sum,vector);
        @statistic[routeChanged](record=count,vector);
        @statistic[originatorCount](record=last,vector);
    gates:
        input socketIn;
        output socketOut;
}
