package batman_hw.batman;

import inet.node.inet.AdhocHost;

//
// Ad hoc node running B.A.T.M.A.N. IV. Same structure as INET's AodvRouter.
//
module BatmanRouter extends AdhocHost
{
    submodules:
        batman: Batman {
            @display("p=825,226");
        }
    connections:
        batman.socketOut --> at.in++;
        batman.socketIn <-- at.out++;
}
