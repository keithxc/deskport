#!/usr/bin/env python3
"""End-to-end test for unpadded tail video packets against real RtpVideoQueue.c + AES-GCM + RS-FEC."""

# Guard direct test/build entrypoints before local imports or output creation.
import sys as _storage_sys
_storage_sys.dont_write_bytecode = True
_storage_sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[1] / 'scripts'))
import build_storage as _build_storage
if __name__ == '__main__':
    _build_storage.bootstrap()

import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
COMMON = ROOT / "moonlight-common-c" / "moonlight-common-c"

HARNESS_C = r"""
#include "Limelight-internal.h"
#include "RtpVideoQueue.h"
#include "rs.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "CHECK FAILED at line %d: %s\n", __LINE__, #cond); \
        abort(); \
    } \
} while (0)

// Minimal global state referenced by RtpVideoQueue.c
int AppVersionQuad[4] = {7, 1, 431, -1};
STREAM_CONFIGURATION StreamConfig;
CONNECTION_LISTENER_CALLBACKS ListenerCallbacks;
uint32_t EncryptionFeaturesEnabled = SS_ENC_VIDEO;

static uint64_t g_fakeMillis = 1000;
uint64_t PltGetMillis(void) { return g_fakeMillis; }

static int g_lostFrames = 0;
static int g_fecStatuses = 0;
static int g_queuedPackets = 0;
static uint8_t g_reassembled[65536];
static size_t g_reassembledLen = 0;
static uint16_t g_lastPacketPayloadLen = 0;
static int g_logs = 0;

static void captureLog(const char* fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    g_logs++;
    fprintf(stderr, "Limelog: %s\n", buf);
}

void notifyFrameLost(unsigned int frameNumber, bool speculative) {
    (void)frameNumber; (void)speculative;
    g_lostFrames++;
}

void connectionSawFrame(uint32_t frameIndex) {
    (void)frameIndex;
}

void connectionSendFrameFecStatus(PSS_FRAME_FEC_STATUS fecStatus) {
    (void)fecStatus;
    g_fecStatuses++;
}

void queueRtpPacket(PRTPV_QUEUE_ENTRY queueEntry) {
    PRTP_PACKET rtp = queueEntry->packet;
    int dataOffset = sizeof(RTP_PACKET) + ((rtp->header & FLAG_EXTENSION) ? 4 : 0);
    PNV_VIDEO_PACKET nv = (PNV_VIDEO_PACKET)(((char*)rtp) + dataOffset);
    int payloadLen = queueEntry->length - dataOffset - (int)sizeof(NV_VIDEO_PACKET);
    CHECK(payloadLen > 0);
    uint8_t* payload = (uint8_t*)(nv + 1);
    if (nv->flags & FLAG_SOF) {
        g_reassembledLen = 0;
        CHECK(payloadLen >= 8);
        // Extract short frame header lastPayloadLen (bytes 4..5, little-endian)
        g_lastPacketPayloadLen = (uint16_t)(payload[4] | ((uint16_t)payload[5] << 8));
        // Skip 8-byte short frame header
        memcpy(g_reassembled + g_reassembledLen, payload + 8, (size_t)(payloadLen - 8));
        g_reassembledLen += (size_t)(payloadLen - 8);
    } else {
        memcpy(g_reassembled + g_reassembledLen, payload, (size_t)payloadLen);
        g_reassembledLen += (size_t)payloadLen;
    }
    g_queuedPackets++;
    free(queueEntry->packet);
}

typedef struct {
    RTP_PACKET rtp;
    uint32_t ext;
    NV_VIDEO_PACKET nv;
} __attribute__((packed)) VideoPacketRaw;

typedef struct {
    uint8_t headerType;
    uint16_t frameProcessingLatency;
    uint8_t frameType;
    uint16_t lastPayloadLen;
    uint16_t reserved;
} __attribute__((packed)) VideoShortFrameHeader;

static void runCase(const char* label, size_t codedLen, int packetSize, int dropShardIdx, bool encrypted) {
    g_lostFrames = 0;
    g_fecStatuses = 0;
    g_queuedPackets = 0;
    g_reassembledLen = 0;
    g_lastPacketPayloadLen = 0;
    g_logs = 0;

    memset(&StreamConfig, 0, sizeof(StreamConfig));
    StreamConfig.packetSize = packetSize;
    for (int i = 0; i < 16; ++i) StreamConfig.remoteInputAesKey[i] = (char)(0x31 + i);
    EncryptionFeaturesEnabled = encrypted ? SS_ENC_VIDEO : 0;

    RTP_VIDEO_QUEUE queue;
    RtpvInitializeQueue(&queue);

    // Deterministic coded video payload (non-zero tail byte so we verify truncation cleanly)
    uint8_t* coded = (uint8_t*)malloc(codedLen);
    CHECK(coded != NULL);
    for (size_t i = 0; i < codedLen; ++i) {
        coded[i] = (uint8_t)(((i * 73 + 19) % 251) + 1);
    }

    const size_t blocksize = (size_t)packetSize + MAX_RTP_HEADER_SIZE;
    const size_t hdrSize = sizeof(VideoPacketRaw); // 32 bytes
    const size_t payloadBlocksize = blocksize - hdrSize;
    CHECK(hdrSize == 32);

    VideoShortFrameHeader fh;
    memset(&fh, 0, sizeof(fh));
    fh.headerType = 0x01;
    fh.frameType = 1;
    uint16_t lastPayloadLen = (uint16_t)((codedLen + sizeof(fh)) % (packetSize - sizeof(NV_VIDEO_PACKET)));
    if (lastPayloadLen == 0) {
        lastPayloadLen = (uint16_t)(packetSize - sizeof(NV_VIDEO_PACKET));
    }
    fh.lastPayloadLen = lastPayloadLen;

    // Build combined [frame_header | coded] and split into shards like Sunshine's concat_and_insert()
    size_t combinedLen = sizeof(fh) + codedLen;
    uint8_t* combined = (uint8_t*)malloc(combinedLen);
    memcpy(combined, &fh, sizeof(fh));
    memcpy(combined + sizeof(fh), coded, codedLen);

    size_t dataShards = (combinedLen + payloadBlocksize - 1) / payloadBlocksize;
    size_t parityShards = 1; // Data saver clean link minimum
    size_t totalShards = dataShards + parityShards;
    size_t currentPayloadSize = combinedLen + dataShards * hdrSize;

    size_t tailRem = currentPayloadSize % blocksize;
    bool unpaddedTail = (tailRem > hdrSize && tailRem < blocksize && dataShards > 0);

    uint8_t** shards = (uint8_t**)calloc(totalShards, sizeof(uint8_t*));
    for (size_t x = 0; x < totalShards; ++x) {
        shards[x] = (uint8_t*)calloc(1, blocksize);
    }

    size_t offset = 0;
    uint16_t lowseq = 100;
    for (size_t x = 0; x < dataShards; ++x) {
        size_t chunk = combinedLen - offset;
        if (chunk > payloadBlocksize) chunk = payloadBlocksize;
        VideoPacketRaw* raw = (VideoPacketRaw*)shards[x];
        raw->nv.frameIndex = 1;
        raw->nv.streamPacketIndex = (uint32_t)(lowseq + x) << 8;
        raw->nv.multiFecFlags = 0x10;
        raw->nv.multiFecBlocks = 0x00;
        raw->nv.flags = FLAG_CONTAINS_PIC_DATA;
        if (x == 0) raw->nv.flags |= FLAG_SOF;
        if (x == dataShards - 1) raw->nv.flags |= FLAG_EOF;
        memcpy(shards[x] + hdrSize, combined + offset, chunk);
        offset += chunk;
    }

    // Encode RS parity over full zero-padded blocksize (exact Sunshine fec::encode)
    reed_solomon* rs = reed_solomon_new((int)dataShards, (int)parityShards);
    CHECK(rs != NULL);
    CHECK(reed_solomon_encode(rs, shards, (int)totalShards, (int)blocksize) == 0);
    reed_solomon_release(rs);

    PPLT_CRYPTO_CONTEXT encCtx = PltCreateCryptoContext();
    PPLT_CRYPTO_CONTEXT decCtx = PltCreateCryptoContext();
    int fecPct = (int)((100 * parityShards) / dataShards);
    if (fecPct == 0) fecPct = 1;

    size_t wireBytesSent = 0;
    size_t paddedBytesBaseline = totalShards * blocksize;

    for (size_t x = 0; x < totalShards; ++x) {
        VideoPacketRaw* raw = (VideoPacketRaw*)shards[x];
        raw->nv.fecInfo = (uint32_t)((x << 12) | (dataShards << 22) | (fecPct << 4));
        raw->rtp.header = 0x80 | FLAG_EXTENSION;
        raw->rtp.sequenceNumber = BE16((uint16_t)(lowseq + x));
        raw->rtp.timestamp = BE32(9000);
        raw->nv.multiFecBlocks = 0x00;
        raw->nv.frameIndex = 1;

        size_t wireLen = (unpaddedTail && x == dataShards - 1) ? tailRem : blocksize;
        wireBytesSent += wireLen;

        if ((int)x == dropShardIdx) {
            continue; // Simulate packet loss on the wire
        }

        // Exact VideoStream.c receive buffer allocation (full decryptedSize + RTPV_QUEUE_ENTRY)
        uint8_t* recvBuf = (uint8_t*)malloc(blocksize + sizeof(RTPV_QUEUE_ENTRY));
        CHECK(recvBuf != NULL);
        int rxLen = (int)wireLen;

        if (encrypted) {
            ENC_VIDEO_HEADER encHdr;
            memset(&encHdr, 0, sizeof(encHdr));
            encHdr.frameNumber = 1;
            uint64_t ctr = x + 1;
            memcpy(encHdr.iv, &ctr, sizeof(ctr));
            encHdr.iv[11] = 'V';
            uint8_t* cipherBuf = (uint8_t*)malloc(wireLen);
            int encOutLen = (int)wireLen;
            CHECK(PltEncryptMessage(encCtx, ALGORITHM_AES_GCM, 0,
                                    (unsigned char*)StreamConfig.remoteInputAesKey, 16,
                                    encHdr.iv, sizeof(encHdr.iv),
                                    encHdr.tag, sizeof(encHdr.tag),
                                    shards[x], (int)wireLen,
                                    cipherBuf, &encOutLen));
            CHECK(encOutLen == (int)wireLen);

            int decOutLen = (int)wireLen;
            CHECK(PltDecryptMessage(decCtx, ALGORITHM_AES_GCM, 0,
                                    (unsigned char*)StreamConfig.remoteInputAesKey, 16,
                                    encHdr.iv, sizeof(encHdr.iv),
                                    encHdr.tag, sizeof(encHdr.tag),
                                    cipherBuf, encOutLen,
                                    recvBuf, &decOutLen));
            CHECK(decOutLen == (int)wireLen);
            rxLen = decOutLen;
            free(cipherBuf);
        } else {
            memcpy(recvBuf, shards[x], wireLen);
        }

        PRTP_PACKET pkt = (PRTP_PACKET)recvBuf;
        pkt->sequenceNumber = BE16(pkt->sequenceNumber);
        pkt->timestamp = BE32(pkt->timestamp);
        pkt->ssrc = BE32(pkt->ssrc);

        int status = RtpvAddPacket(&queue, pkt, rxLen, (PRTPV_QUEUE_ENTRY)(recvBuf + blocksize));
        if (status != RTPF_RET_QUEUED) {
            free(recvBuf);
        }
    }

    CHECK(g_lostFrames == 0);
    CHECK(g_logs == 0);
    CHECK(g_queuedPackets == (int)dataShards);
    CHECK(g_lastPacketPayloadLen == lastPayloadLen);
    // When tail shard was not lost, exact length matches codedLen; when tail shard WAS
    // reconstructed by RS FEC, trailing bytes after codedLen are zero padding (Annex B / lastPayloadLen).
    CHECK(g_reassembledLen >= codedLen);
    CHECK(memcmp(g_reassembled, coded, codedLen) == 0);
    if (dropShardIdx != (int)(dataShards - 1)) {
        CHECK(g_reassembledLen == codedLen);
    } else {
        for (size_t i = codedLen; i < g_reassembledLen; ++i) {
            CHECK(g_reassembled[i] == 0);
        }
    }
    if (unpaddedTail) {
        CHECK(wireBytesSent == paddedBytesBaseline - (blocksize - tailRem));
    } else {
        CHECK(wireBytesSent == paddedBytesBaseline);
    }

    PltDestroyCryptoContext(encCtx);
    PltDestroyCryptoContext(decCtx);
    RtpvCleanupQueue(&queue);
    for (size_t x = 0; x < totalShards; ++x) free(shards[x]);
    free(shards);
    free(combined);
    free(coded);
    printf("PASS: %-32s coded=%4zu wire=%4zu (saved %4zu B) drop=%2d enc=%d\n",
           label, codedLen, wireBytesSent, paddedBytesBaseline - wireBytesSent, dropShardIdx, encrypted ? 1 : 0);
}

int main(void) {
    ListenerCallbacks.logMessage = captureLog;
    reed_solomon_init();

    // Test both remote 1024 B and LAN 1392 B packet sizes, encrypted and unencrypted,
    // with no loss, shard-0 loss (FEC using unpadded tail!), and tail-shard loss!
    const int sizes[] = {1024, 1392};
    for (int s = 0; s < 2; ++s) {
        int ps = sizes[s];
        size_t payloadBlock = (size_t)ps - sizeof(NV_VIDEO_PACKET);
        for (int enc = 0; enc < 2; ++enc) {
            // 1-packet tiny frame (e.g. 750 B clock tick)
            runCase("1pkt-clock-750B", 750, ps, -1, enc != 0);
            runCase("1pkt-clock-750B-drop0", 750, ps, 0, enc != 0);
            // 2-packet small animation (e.g. 1250 B spinner)
            runCase("2pkt-spinner-1250B", 1250, ps, -1, enc != 0);
            runCase("2pkt-spinner-1250B-drop0", 1250, ps, 0, enc != 0);
            runCase("2pkt-spinner-1250B-dropTail", 1250, ps, 1, enc != 0);
            // 3-packet medium update (2500 B)
            runCase("3pkt-update-2500B", 2500, ps, -1, enc != 0);
            runCase("3pkt-update-2500B-drop1", 2500, ps, 1, enc != 0);
            runCase("3pkt-update-2500B-dropTail", 2500, ps, 2, enc != 0);
            // Exact blocksize multiple (no padding -> full-size path)
            size_t exactTwo = 2 * payloadBlock - sizeof(VideoShortFrameHeader);
            runCase("2pkt-exact-multiple", exactTwo, ps, -1, enc != 0);
            runCase("2pkt-exact-multiple-drop0", exactTwo, ps, 0, enc != 0);
        }
    }
    puts("ALL UNPADDED TAIL VIDEO PACKET + REAL RTPVIDEOQUEUE + AES-GCM + RS-FEC TESTS PASSED.");
    return 0;
}
"""


def main() -> None:
    cflags = subprocess.check_output(["pkg-config", "--cflags", "openssl"], text=True).split()
    libs = subprocess.check_output(["pkg-config", "--libs", "openssl"], text=True).split()
    cc = os.environ.get("CC", "cc")

    with tempfile.TemporaryDirectory(prefix="deskport-unpadded-tail-") as tmp:
        td = Path(tmp)
        src = td / "harness.c"
        src.write_text(HARNESS_C)
        exe = td / "test_unpadded_tail"

        inc = [
            f"-I{COMMON / 'src'}",
            f"-I{COMMON / 'enet' / 'include'}",
            f"-I{COMMON / 'nanors'}",
            f"-I{COMMON / 'nanors' / 'deps' / 'obl'}",
            *cflags,
        ]
        c_files = [
            str(src),
            str(COMMON / "src" / "RtpVideoQueue.c"),
            str(COMMON / "src" / "PlatformCrypto.c"),
            str(COMMON / "nanors" / "rs.c"),
            str(COMMON / "nanors" / "deps" / "obl" / "oblas_common.c"),
            str(COMMON / "nanors" / "deps" / "obl" / "oblas_lite.c"),
        ]
        subprocess.run([cc, "-O2", "-Wall", *inc, *c_files, *libs, "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
