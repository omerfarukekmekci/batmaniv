package batman_hw.batman;

//
// Network-level helper for Q3 (added by the group, not part of the provided files).
// Counts routeAdded / routeChanged / routeDeleted signals of every IPv4 routing
// table after the warm-up period, for any routing protocol, and records the
// numForwarded counter of each node's ipv4.ip module at the end of the run.
//
simple RouteChangeMeter
{
    parameters:
        @class(inet::RouteChangeMeter);
        @display("i=block/table2");
}
