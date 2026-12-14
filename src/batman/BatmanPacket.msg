import inet.common.INETDefs;
import inet.common.packet.chunk.Chunk;
import inet.networklayer.contract.ipv4.Ipv4Address;

namespace inet;

//
// B.A.T.M.A.N. IV originator message (OGM).
// 20 bytes fixed part + 5 bytes per HNA entry.
//
class BatmanOgm extends FieldsChunk
{
    chunkLength = B(20);
    uint8_t version = 4;
    bool directLink = false;
    bool unidirectional = false;
    uint8_t ttl;
    uint16_t seqNum;              // wraps around
    Ipv4Address originator;
    Ipv4Address prevSender;
    uint8_t tq;
    Ipv4Address hnaPrefix[];
    uint8_t hnaPrefixLength[];
}

//
// Self-message that carries an OGM until its (jittered) send time.
//
message BatmanDelayedSend
{
    cPacket *ogmPacket @owned;
}
