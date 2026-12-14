package batman_hw.batman;

//
// Network-level helper (provided). Counts the routing control traffic that every
// node hands to its IPv4 layer, for any routing protocol:
//   - UDP port 4305 (B.A.T.M.A.N.), UDP port 654 (AODV), IP protocol MANET (DSDV).
// Place one instance in the network. Size = payload + UDP (8 B, if any) + IPv4 (20 B).
//
simple ControlOverheadMeter
{
    parameters:
        @class(inet::ControlOverheadMeter);
        @display("i=block/cogwheel");
        @signal[routingControlBytes](type=long);
        @signal[routingControlPackets](type=long);
        @statistic[routingControlBytes](record=sum,vector(sum));
        @statistic[routingControlPackets](record=count);
}
