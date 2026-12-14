package batman_hw.simulations;

import batman_hw.batman.RouteChangeMeter;

//
// Q3_Mesh plus a route-change meter (added by the group). The provided
// Q3_Mesh network is not modified; the Q3 configurations use this one.
//
network Q3_MeshStats extends Q3_Mesh
{
    submodules:
        routeMeter: RouteChangeMeter {
            @display("p=50,330");
        }
}
