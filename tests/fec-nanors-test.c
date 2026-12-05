// Verifies nanors integration with real RtpVideoQueue.c and RtpAudioQueue.c:
// multi-shard video FEC recovery (including large blocks) and 4+2 audio FEC
// recovery with the OpenFEC parity matrix override.
#include "Limelight-internal.h"
#include "rs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); exit(1); } } while (0)

STREAM_CONFIGURATION StreamConfig;
CONNECTION_LISTENER_CALLBACKS ListenerCallbacks;
SERVER_INFORMATION ServerInfo;
int AppVersionQuad[4] = {7, 1, 431, -1};
int AudioPacketDuration = 5;

static int videoDelivered = 0;
static int videoFecReports = 0;
static unsigned char* videoRecoveredPayloads[256];
static int videoRecoveredLengths[256];

void queueRtpPacket(PRTPV_QUEUE_ENTRY entry) {
    CHECK(videoDelivered < 256);
    int off = sizeof(RTP_PACKET) + 4 + sizeof(NV_VIDEO_PACKET);
    CHECK(entry->length >= off);
    int plen = entry->length - off;
    videoRecoveredPayloads[videoDelivered] = malloc((size_t)plen);
    CHECK(videoRecoveredPayloads[videoDelivered] != NULL);
    memcpy(videoRecoveredPayloads[videoDelivered], ((unsigned char*)entry->packet) + off, (size_t)plen);
    videoRecoveredLengths[videoDelivered] = plen;
    videoDelivered++;
    free(entry->packet);
}

void notifyFrameLost(unsigned int frameNumber, bool speculative) {
    (void)frameNumber; (void)speculative;
}
void connectionSawFrame(uint32_t frameIndex) { (void)frameIndex; }
void connectionSendFrameFecStatus(PSS_FRAME_FEC_STATUS fecStatus) {
    (void)fecStatus;
    videoFecReports++;
}
uint64_t PltGetMillis(void) { return 1000; }

static void testVideoFecBlock(int dataShards, int parityShards, int packetSize, int dropCount) {
    memset(&StreamConfig, 0, sizeof(StreamConfig));
    StreamConfig.packetSize = packetSize;

    RTP_VIDEO_QUEUE queue;
    RtpvInitializeQueue(&queue);

    int headerOff = (int)sizeof(RTP_PACKET) + 4;
    int receiveSize = packetSize + MAX_RTP_HEADER_SIZE;
    int total = dataShards + parityShards;
    int fecPercent = (100 * parityShards) / dataShards;
    // Match Sunshine/RtpVideoQueue rounding: ensure parityShards == (dataShards * fecPercent + 99) / 100
    while ((dataShards * fecPercent + 99) / 100 < parityShards) fecPercent++;
    CHECK((dataShards * fecPercent + 99) / 100 == parityShards);

    unsigned char** shards = calloc((size_t)total, sizeof(unsigned char*));
    CHECK(shards != NULL);
    for (int i = 0; i < total; i++) {
        shards[i] = calloc(1, (size_t)receiveSize);
        CHECK(shards[i] != NULL);
    }

    // Build data shards with valid RTP + NV_VIDEO_PACKET headers and patterned payloads.
    uint16_t baseSeq = 100;
    for (int i = 0; i < dataShards; i++) {
        PRTP_PACKET rtp = (PRTP_PACKET)shards[i];
        rtp->header = FLAG_EXTENSION;
        rtp->sequenceNumber = (uint16_t)(baseSeq + i);
        rtp->timestamp = 90000;
        PNV_VIDEO_PACKET nv = (PNV_VIDEO_PACKET)(shards[i] + headerOff);
        nv->streamPacketIndex = LE32((uint32_t)((baseSeq + i) << 8));
        nv->frameIndex = LE32(1);
        nv->flags = FLAG_CONTAINS_PIC_DATA | (i == 0 ? FLAG_SOF : 0) | (i == dataShards - 1 ? FLAG_EOF : 0);
        nv->multiFecFlags = 0x10;
        nv->multiFecBlocks = 0x00;
        nv->fecInfo = LE32(((uint32_t)dataShards << 22) | ((uint32_t)i << 12) | ((uint32_t)fecPercent << 4));

        unsigned char* payload = shards[i] + headerOff + sizeof(NV_VIDEO_PACKET);
        int payloadLen = packetSize - (int)sizeof(NV_VIDEO_PACKET);
        for (int b = 0; b < payloadLen; b++) {
            payload[b] = (unsigned char)((i * 37 + b * 13 + 7) & 0xFF);
        }
    }

    // Encode parity shards across the packet buffer (identical to Sunshine/RtpVideoQueue layout).
    reed_solomon* enc = reed_solomon_new(dataShards, parityShards);
    CHECK(enc != NULL);
    CHECK(reed_solomon_encode(enc, shards, total, receiveSize) == 0);
    reed_solomon_release(enc);

    // Fix up RTP and non-recovered NV fields on parity shards just like Sunshine does,
    // preserving the RS-encoded streamPacketIndex, flags and payload bytes.
    for (int p = 0; p < parityShards; p++) {
        int idx = dataShards + p;
        PRTP_PACKET rtp = (PRTP_PACKET)shards[idx];
        rtp->header = FLAG_EXTENSION;
        rtp->sequenceNumber = (uint16_t)(baseSeq + idx);
        rtp->timestamp = 90000;
        PNV_VIDEO_PACKET nv = (PNV_VIDEO_PACKET)(shards[idx] + headerOff);
        nv->frameIndex = LE32(1);
        nv->multiFecFlags = 0x10;
        nv->multiFecBlocks = 0x00;
        nv->fecInfo = LE32(((uint32_t)dataShards << 22) | ((uint32_t)idx << 12) | ((uint32_t)fecPercent << 4));
    }

    videoDelivered = 0;
    videoFecReports = 0;
    int bufSize = receiveSize + (int)sizeof(RTPV_QUEUE_ENTRY);

    // Submit all shards except `dropCount` dropped data shards.
    for (int i = 0; i < total; i++) {
        if (i < dataShards && (i % 3 == 0) && (i / 3) < dropCount) {
            continue; // simulated loss
        }
        unsigned char* pktBuf = malloc((size_t)bufSize);
        CHECK(pktBuf != NULL);
        memcpy(pktBuf, shards[i], (size_t)receiveSize);
        int pktLen = headerOff + packetSize;
        int st = RtpvAddPacket(&queue, (PRTP_PACKET)pktBuf, pktLen, (PRTPV_QUEUE_ENTRY)&pktBuf[receiveSize]);
        if (st != RTPF_RET_QUEUED) free(pktBuf);
    }

    CHECK(videoDelivered == dataShards);
    CHECK(videoFecReports >= 1);

    int payloadLen = packetSize - (int)sizeof(NV_VIDEO_PACKET);
    for (int i = 0; i < dataShards; i++) {
        CHECK(videoRecoveredLengths[i] == payloadLen);
        CHECK(memcmp(videoRecoveredPayloads[i], shards[i] + headerOff + sizeof(NV_VIDEO_PACKET), (size_t)payloadLen) == 0);
        free(videoRecoveredPayloads[i]);
        videoRecoveredPayloads[i] = NULL;
    }

    for (int i = 0; i < total; i++) free(shards[i]);
    free(shards);
    RtpvCleanupQueue(&queue);
}

static void testAudioFecRecovery(void) {
    RTP_AUDIO_QUEUE queue;
    RtpaInitializeQueue(&queue);

    // Prepare 4 data shards + 2 parity shards using the OpenFEC audio matrix.
    const uint16_t payloadSize = 120;
    unsigned char data[RTPA_DATA_SHARDS][payloadSize];
    unsigned char parity[RTPA_FEC_SHARDS][payloadSize];
    unsigned char* shards[RTPA_TOTAL_SHARDS];
    for (int i = 0; i < RTPA_DATA_SHARDS; i++) {
        for (int b = 0; b < payloadSize; b++) {
            data[i][b] = (unsigned char)((i * 53 + b * 19 + 3) & 0xFF);
        }
        shards[i] = data[i];
    }
    for (int p = 0; p < RTPA_FEC_SHARDS; p++) {
        memset(parity[p], 0, payloadSize);
        shards[RTPA_DATA_SHARDS + p] = parity[p];
    }

    // Encode with the same OpenFEC parity matrix configured on queue.rs.
    CHECK(reed_solomon_encode(queue.rs, shards, RTPA_TOTAL_SHARDS, payloadSize) == 0);

    // Helper to build an audio RTP data packet.
    const uint16_t baseSeq = 40; // multiple of 4
    const uint32_t baseTs = 2000;
    const uint32_t ssrc = 0x12345678u;

    // First synchronize with a complete block [36..39].
    for (int i = 0; i < RTPA_DATA_SHARDS; i++) {
        unsigned char buf[sizeof(RTP_PACKET) + payloadSize];
        PRTP_PACKET rtp = (PRTP_PACKET)buf;
        memset(rtp, 0, sizeof(*rtp));
        rtp->header = 0x80;
        rtp->packetType = 97;
        rtp->sequenceNumber = (uint16_t)(baseSeq - 4 + i);
        rtp->timestamp = baseTs - 20 + (uint32_t)(i * AudioPacketDuration);
        rtp->ssrc = ssrc;
        memset(buf + sizeof(RTP_PACKET), 0xAA, payloadSize);
        RtpaAddPacket(&queue, rtp, (uint16_t)sizeof(buf));
    }

    // Now send block [40..43], dropping shards 1 and 2, and sending both parity shards 0 and 1.
    for (int i = 0; i < RTPA_DATA_SHARDS; i++) {
        if (i == 1 || i == 2) continue;
        unsigned char buf[sizeof(RTP_PACKET) + payloadSize];
        PRTP_PACKET rtp = (PRTP_PACKET)buf;
        memset(rtp, 0, sizeof(*rtp));
        rtp->header = 0x80;
        rtp->packetType = 97;
        rtp->sequenceNumber = (uint16_t)(baseSeq + i);
        rtp->timestamp = baseTs + (uint32_t)(i * AudioPacketDuration);
        rtp->ssrc = ssrc;
        memcpy(buf + sizeof(RTP_PACKET), data[i], payloadSize);
        RtpaAddPacket(&queue, rtp, (uint16_t)sizeof(buf));
    }

    int readyStatus = 0;
    for (int p = 0; p < RTPA_FEC_SHARDS; p++) {
        unsigned char buf[sizeof(RTP_PACKET) + sizeof(AUDIO_FEC_HEADER) + payloadSize];
        PRTP_PACKET rtp = (PRTP_PACKET)buf;
        memset(rtp, 0, sizeof(*rtp));
        rtp->header = 0x80;
        rtp->packetType = 127;
        rtp->sequenceNumber = (uint16_t)(1000 + p);
        PAUDIO_FEC_HEADER fh = (PAUDIO_FEC_HEADER)(buf + sizeof(RTP_PACKET));
        memset(fh, 0, sizeof(*fh));
        fh->fecShardIndex = (uint8_t)p;
        fh->payloadType = 97;
        fh->baseSequenceNumber = BE16(baseSeq);
        fh->baseTimestamp = BE32(baseTs);
        fh->ssrc = BE32(ssrc);
        memcpy(buf + sizeof(RTP_PACKET) + sizeof(AUDIO_FEC_HEADER), parity[p], payloadSize);
        readyStatus = RtpaAddPacket(&queue, rtp, (uint16_t)sizeof(buf));
    }
    CHECK(RTPQ_PACKET_READY(readyStatus));

    // Drain recovered packets 1, 2, 3 (packet 0 was handled immediately).
    int recoveredCount = 0;
    uint16_t outLen = 0;
    void* raw;
    while ((raw = RtpaGetQueuedPacket(&queue, 0, &outLen)) != NULL) {
        CHECK(outLen == sizeof(RTP_PACKET) + payloadSize);
        PRTP_PACKET rtp = (PRTP_PACKET)raw;
        int idx = (int)(rtp->sequenceNumber - baseSeq);
        CHECK(idx >= 1 && idx <= 3);
        CHECK(memcmp(((unsigned char*)raw) + sizeof(RTP_PACKET), data[idx], payloadSize) == 0);
        free(raw);
        recoveredCount++;
    }
    CHECK(recoveredCount == 3);

    RtpaCleanupQueue(&queue);
}

int main(void) {
    testVideoFecBlock(16, 4, 896, 2);
    testVideoFecBlock(64, 13, 896, 5);
    testVideoFecBlock(200, 40, 896, 12);
    testAudioFecRecovery();
    puts("PASS: nanors video and audio FEC recovery verified");
    return 0;
}
