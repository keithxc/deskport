#!/usr/bin/env python3
"""End-to-end encrypted RTSP keep-alive + pipelining test against real RtspConnection.c."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
COMMON = ROOT / "moonlight-common-c" / "moonlight-common-c"

HARNESS_C = r"""
#include "Limelight-internal.h"
#include "Rtsp.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

// Minimal global state normally defined in Connection.c / AudioStream.c / VideoStream.c
struct sockaddr_storage RemoteAddr;
struct sockaddr_storage LocalAddr;
SOCKADDR_LEN AddrLen;
int AppVersionQuad[4] = {7, 1, 431, -1};
STREAM_CONFIGURATION StreamConfig;
CONNECTION_LISTENER_CALLBACKS ListenerCallbacks;
DECODER_RENDERER_CALLBACKS VideoCallbacks;
AUDIO_RENDERER_CALLBACKS AudioCallbacks;
int NegotiatedVideoFormat;
volatile bool ConnectionInterrupted;
bool HighQualitySurroundSupported;
bool HighQualitySurroundEnabled;
OPUS_MULTISTREAM_CONFIGURATION NormalQualityOpusConfig;
OPUS_MULTISTREAM_CONFIGURATION HighQualityOpusConfig;
int AudioPacketDuration;
bool AudioEncryptionEnabled;
bool ReferenceFrameInvalidationSupported;
uint16_t RtspPortNumber;
uint16_t RtspConnectPortNumber;
uint16_t ControlPortNumber;
uint16_t AudioPortNumber;
uint16_t VideoPortNumber;
SS_PING AudioPingPayload;
SS_PING VideoPingPayload;
uint32_t ControlConnectData;
uint32_t SunshineFeatureFlags;
uint32_t EncryptionFeaturesSupported;
uint32_t EncryptionFeaturesRequested;
uint32_t EncryptionFeaturesEnabled;
int OriginalVideoBitrate;
static int g_audioPortNotified = 0;

int notifyAudioPortNegotiationComplete(void) { g_audioPortNotified++; return 0; }

static void log_cb(const char* fmt, ...) { (void)fmt; }

#define ENC_BIT 0x80000000U
typedef struct {
    uint32_t typeAndLength;
    uint32_t sequenceNumber;
    uint8_t tag[16];
} EncHeader;

typedef struct {
    int listenFd;
    volatile int stop;
    int connections;
    int commandCount;
    char commands[16][16];
    int keepAliveFlags[16];
    char announceBody[2048];
    uint8_t key[16];
} ServerState;

static int recv_exact(int fd, void* buf, size_t len) {
    uint8_t* p = (uint8_t*)buf;
    size_t got = 0;
    while (got < len) {
        ssize_t n = recv(fd, p + got, len - got, 0);
        if (n <= 0) return -1;
        got += (size_t)n;
    }
    return 0;
}

static int send_all(int fd, const void* buf, size_t len) {
    const uint8_t* p = (const uint8_t*)buf;
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, p + sent, len - sent, 0);
        if (n <= 0) return -1;
        sent += (size_t)n;
    }
    return 0;
}

static void* server_thread(void* arg) {
    ServerState* st = (ServerState*)arg;
    PPLT_CRYPTO_CONTEXT decCtx = PltCreateCryptoContext();
    PPLT_CRYPTO_CONTEXT encCtx = PltCreateCryptoContext();
    uint32_t serverSeq = 0;

    while (!st->stop) {
        struct timeval tv = {0, 100000};
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(st->listenFd, &rfds);
        int sr = select(st->listenFd + 1, &rfds, NULL, NULL, &tv);
        if (sr <= 0) continue;

        int conn = accept(st->listenFd, NULL, NULL);
        if (conn < 0) continue;
        int one = 1;
        setsockopt(conn, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        st->connections++;

        for (;;) {
            EncHeader hdr;
            if (recv_exact(conn, &hdr, sizeof(hdr)) != 0) break;
            uint32_t tal = ntohl(hdr.typeAndLength);
            uint32_t seq = ntohl(hdr.sequenceNumber);
            if (!(tal & ENC_BIT)) break;
            uint32_t clen = tal & ~ENC_BIT;
            if (clen == 0 || clen > 8192) break;
            uint8_t* ct = (uint8_t*)malloc(clen);
            uint8_t* pt = (uint8_t*)malloc(clen + 1);
            if (recv_exact(conn, ct, clen) != 0) { free(ct); free(pt); break; }

            uint8_t iv[12] = {0};
            iv[0] = (uint8_t)(seq >> 0);
            iv[1] = (uint8_t)(seq >> 8);
            iv[2] = (uint8_t)(seq >> 16);
            iv[3] = (uint8_t)(seq >> 24);
            iv[10] = 'C'; iv[11] = 'R';

            int ptLen = (int)clen;
            bool ok = PltDecryptMessage(decCtx, ALGORITHM_AES_GCM, 0,
                                        st->key, sizeof(st->key), iv, sizeof(iv),
                                        hdr.tag, sizeof(hdr.tag), ct, (int)clen, pt, &ptLen);
            free(ct);
            if (!ok) { free(pt); break; }
            pt[ptLen] = '\0';

            RTSP_MESSAGE req;
            if (parseRtspMessage(&req, (char*)pt, ptLen) != RTSP_ERROR_SUCCESS) {
                free(pt);
                break;
            }
            const char* cmd = req.message.request.command;
            const char* target = req.message.request.target;
            const char* ka = getOptionContent(req.options, "X-DP-Keep-Alive");
            bool keep = ka != NULL && strcmp(ka, "1") == 0 && strcmp(cmd, "PLAY") != 0;

            if (st->commandCount < 16) {
                snprintf(st->commands[st->commandCount], sizeof(st->commands[0]), "%s", cmd);
                st->keepAliveFlags[st->commandCount] = keep ? 1 : 0;
                st->commandCount++;
            }

            char resp[2048];
            if (strcmp(cmd, "OPTIONS") == 0) {
                snprintf(resp, sizeof(resp), "RTSP/1.0 200 OK\r\nCSeq: %d\r\n\r\n", req.sequenceNumber);
            } else if (strcmp(cmd, "DESCRIBE") == 0) {
                snprintf(resp, sizeof(resp),
                    "RTSP/1.0 200 OK\r\nCSeq: %d\r\n\r\n"
                    "a=x-ss-general.featureFlags:1\n"
                    "a=x-ss-general.encryptionSupported:5\n"
                    "a=x-ss-general.encryptionRequested:1\n"
                    "a=x-nv-video[0].refPicInvalidation\n"
                    "sprop-parameter-sets=AAAAAU\n"
                    "a=fmtp:97 surround-params=21101\n",
                    req.sequenceNumber);
            } else if (strcmp(cmd, "SETUP") == 0) {
                if (strstr(target, "audio")) {
                    snprintf(resp, sizeof(resp),
                        "RTSP/1.0 200 OK\r\nCSeq: %d\r\n"
                        "Session: DEADBEEFCAFE;timeout = 90\r\n"
                        "Transport: server_port=48100\r\n"
                        "X-SS-Ping-Payload: 0123456789ABCDEF\r\n\r\n",
                        req.sequenceNumber);
                } else if (strstr(target, "video")) {
                    snprintf(resp, sizeof(resp),
                        "RTSP/1.0 200 OK\r\nCSeq: %d\r\n"
                        "Session: DEADBEEFCAFE;timeout = 90\r\n"
                        "Transport: server_port=48098\r\n"
                        "X-SS-Ping-Payload: FEDCBA9876543210\r\n\r\n",
                        req.sequenceNumber);
                } else {
                    snprintf(resp, sizeof(resp),
                        "RTSP/1.0 200 OK\r\nCSeq: %d\r\n"
                        "Session: DEADBEEFCAFE;timeout = 90\r\n"
                        "Transport: server_port=48099\r\n"
                        "X-SS-Connect-Data: 424242\r\n\r\n",
                        req.sequenceNumber);
                }
            } else if (strcmp(cmd, "ANNOUNCE") == 0) {
                if (req.payload && req.payloadLength > 0) {
                    size_t copyLen = (size_t)req.payloadLength < sizeof(st->announceBody) - 1
                        ? (size_t)req.payloadLength : sizeof(st->announceBody) - 1;
                    memcpy(st->announceBody, req.payload, copyLen);
                    st->announceBody[copyLen] = '\0';
                }
                snprintf(resp, sizeof(resp), "RTSP/1.0 200 OK\r\nCSeq: %d\r\n\r\n", req.sequenceNumber);
            } else if (strcmp(cmd, "PLAY") == 0) {
                snprintf(resp, sizeof(resp), "RTSP/1.0 200 OK\r\nCSeq: %d\r\n\r\n", req.sequenceNumber);
            } else {
                snprintf(resp, sizeof(resp), "RTSP/1.0 404 NOT FOUND\r\nCSeq: %d\r\n\r\n", req.sequenceNumber);
            }

            freeMessage(&req);
            free(pt);

            int respLen = (int)strlen(resp);
            uint8_t* outBuf = (uint8_t*)malloc(sizeof(EncHeader) + (size_t)respLen);
            EncHeader* outHdr = (EncHeader*)outBuf;
            serverSeq++;
            uint8_t outIv[12] = {0};
            outIv[0] = (uint8_t)(serverSeq >> 0);
            outIv[1] = (uint8_t)(serverSeq >> 8);
            outIv[2] = (uint8_t)(serverSeq >> 16);
            outIv[3] = (uint8_t)(serverSeq >> 24);
            outIv[10] = 'H'; outIv[11] = 'R';

            int outCtLen = respLen;
            outHdr->typeAndLength = htonl(ENC_BIT | (uint32_t)respLen);
            outHdr->sequenceNumber = htonl(serverSeq);
            ok = PltEncryptMessage(encCtx, ALGORITHM_AES_GCM, 0,
                                   st->key, sizeof(st->key), outIv, sizeof(outIv),
                                   outHdr->tag, sizeof(outHdr->tag),
                                   (uint8_t*)resp, respLen,
                                   outBuf + sizeof(EncHeader), &outCtLen);
            if (!ok || send_all(conn, outBuf, sizeof(EncHeader) + (size_t)outCtLen) != 0) {
                free(outBuf);
                break;
            }
            free(outBuf);
            if (!keep) break;
        }
        shutdown(conn, SHUT_RDWR);
        close(conn);
    }

    PltDestroyCryptoContext(decCtx);
    PltDestroyCryptoContext(encCtx);
    return NULL;
}

static int run_case(bool keepAlive) {
    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in bindAddr;
    memset(&bindAddr, 0, sizeof(bindAddr));
    bindAddr.sin_family = AF_INET;
    bindAddr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(lfd, (struct sockaddr*)&bindAddr, sizeof(bindAddr)) != 0 || listen(lfd, 32) != 0) {
        fprintf(stderr, "bind/listen failed\n");
        return 1;
    }
    socklen_t blen = sizeof(bindAddr);
    getsockname(lfd, (struct sockaddr*)&bindAddr, &blen);
    uint16_t port = ntohs(bindAddr.sin_port);

    ServerState st;
    memset(&st, 0, sizeof(st));
    st.listenFd = lfd;
    for (int i = 0; i < 16; i++) st.key[i] = (uint8_t)(i + 1);

    pthread_t th;
    pthread_create(&th, NULL, server_thread, &st);

    memset(&RemoteAddr, 0, sizeof(RemoteAddr));
    memset(&LocalAddr, 0, sizeof(LocalAddr));
    struct sockaddr_in* sin = (struct sockaddr_in*)&RemoteAddr;
    sin->sin_family = AF_INET;
    sin->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    AddrLen = sizeof(struct sockaddr_in);

    LiInitializeStreamConfiguration(&StreamConfig);
    StreamConfig.width = 2848;
    StreamConfig.height = 1780;
    StreamConfig.fps = 60;
    StreamConfig.bitrate = 20000;
    StreamConfig.packetSize = 896;
    StreamConfig.streamingRemotely = STREAM_CFG_REMOTE;
    StreamConfig.audioConfiguration = AUDIO_CONFIGURATION_STEREO;
    StreamConfig.supportedVideoFormats = VIDEO_FORMAT_H265 | VIDEO_FORMAT_H264;
    StreamConfig.encryptionFlags = ENCFLG_AUDIO;
    memcpy(StreamConfig.remoteInputAesKey, st.key, sizeof(st.key));
    OriginalVideoBitrate = StreamConfig.bitrate;

    memset(&ListenerCallbacks, 0, sizeof(ListenerCallbacks));
    ListenerCallbacks.logMessage = log_cb;
    memset(&AudioCallbacks, 0, sizeof(AudioCallbacks));

    RtspPortNumber = port;
    RtspConnectPortNumber = port;
    ControlPortNumber = 0;
    AudioPortNumber = 0;
    VideoPortNumber = 0;
    NegotiatedVideoFormat = 0;
    ControlConnectData = 0;
    ConnectionInterrupted = false;
    g_audioPortNotified = 0;

    char url[64];
    snprintf(url, sizeof(url), "rtspenc://127.0.0.1:%u", port);
    SERVER_INFORMATION info;
    LiInitializeServerInformation(&info);
    info.address = "127.0.0.1";
    info.serverInfoAppVersion = "7.1.431.-1";
    info.serverInfoGfeVersion = "3.23.0.74";
    info.rtspSessionUrl = url;
    info.serverCodecModeSupport = SCM_H264 | SCM_HEVC;
    info.rtspKeepAlive = keepAlive;

    int rc = performRtspHandshake(&info);
    st.stop = 1;
    pthread_join(th, NULL);
    close(lfd);

    if (rc != 0) {
        fprintf(stderr, "keepAlive=%d performRtspHandshake failed: %d\n", keepAlive, rc);
        return 1;
    }
    if (AudioPortNumber != 48100 || VideoPortNumber != 48098 || ControlPortNumber != 48099 ||
        ControlConnectData != 424242 || NegotiatedVideoFormat != VIDEO_FORMAT_H265 ||
        !ReferenceFrameInvalidationSupported || g_audioPortNotified != 1 ||
        memcmp(AudioPingPayload.payload, "0123456789ABCDEF", 16) != 0 ||
        memcmp(VideoPingPayload.payload, "FEDCBA9876543210", 16) != 0 ||
        strstr(st.announceBody, "48098") == NULL) {
        fprintf(stderr, "keepAlive=%d unexpected negotiated state\n", keepAlive);
        return 1;
    }

    if (!keepAlive) {
        const char* expected[7] = {"OPTIONS", "DESCRIBE", "SETUP", "SETUP", "SETUP", "ANNOUNCE", "PLAY"};
        if (st.connections != 7 || st.commandCount != 7) {
            fprintf(stderr, "legacy expected 7 conns / 7 cmds, got %d / %d\n", st.connections, st.commandCount);
            return 1;
        }
        for (int i = 0; i < 7; i++) {
            if (strcmp(st.commands[i], expected[i]) != 0 || st.keepAliveFlags[i] != 0) {
                fprintf(stderr, "legacy cmd[%d] mismatch: %s ka=%d\n", i, st.commands[i], st.keepAliveFlags[i]);
                return 1;
            }
        }
    } else {
        const char* expected[6] = {"DESCRIBE", "SETUP", "SETUP", "SETUP", "ANNOUNCE", "PLAY"};
        const int expectedKa[6] = {1, 1, 1, 1, 1, 0};
        if (st.connections != 1 || st.commandCount != 6) {
            fprintf(stderr, "keep-alive expected 1 conn / 6 cmds, got %d / %d\n", st.connections, st.commandCount);
            return 1;
        }
        for (int i = 0; i < 6; i++) {
            if (strcmp(st.commands[i], expected[i]) != 0 || st.keepAliveFlags[i] != expectedKa[i]) {
                fprintf(stderr, "keep-alive cmd[%d] mismatch: %s ka=%d\n", i, st.commands[i], st.keepAliveFlags[i]);
                return 1;
            }
        }
    }
    return 0;
}

int main(void) {
    if (run_case(false) != 0) return 1;
    if (run_case(true) != 0) return 1;
    puts("PASS: encrypted RTSP legacy (7 TCP) and DeskPort keep-alive/pipelined (1 TCP, 6 cmds) verified");
    return 0;
}
"""


def main():
    with tempfile.TemporaryDirectory(prefix="dp-rtsp-keepalive-") as tmp:
        build_dir = Path(tmp)
        harness = build_dir / "rtsp_test.c"
        harness.write_text(HARNESS_C)
        binary = build_dir / "rtsp_test"
        sources = [
            harness,
            COMMON / "enet" / "callbacks.c",
            COMMON / "enet" / "compress.c",
            COMMON / "enet" / "host.c",
            COMMON / "enet" / "list.c",
            COMMON / "enet" / "packet.c",
            COMMON / "enet" / "peer.c",
            COMMON / "enet" / "protocol.c",
            COMMON / "enet" / "unix.c",
            COMMON / "src" / "RtspConnection.c",
            COMMON / "src" / "RtspParser.c",
            COMMON / "src" / "SdpGenerator.c",
            COMMON / "src" / "PlatformCrypto.c",
            COMMON / "src" / "PlatformSockets.c",
            COMMON / "src" / "Platform.c",
            COMMON / "src" / "Misc.c",
        ]
        cflags = subprocess.check_output(["pkg-config", "--cflags", "openssl"], text=True).split()
        libs = subprocess.check_output(["pkg-config", "--libs", "openssl"], text=True).split()
        cmd = [
            os.environ.get("CC", "cc"),
            "-std=gnu99",
            "-O2",
            "-DHAS_SOCKLEN_T",
            f"-I{COMMON / 'src'}",
            f"-I{COMMON / 'enet' / 'include'}",
            f"-I{COMMON / 'nanors'}",
            f"-I{COMMON / 'nanors' / 'deps' / 'obl'}",
        ]
        if sys.platform != "darwin":
            cmd.append("-DHAVE_CLOCK_GETTIME=1")
        cmd.extend(cflags)
        cmd.extend(str(s) for s in sources)
        cmd.extend(["-o", str(binary)])
        cmd.extend(libs)
        cmd.append("-lpthread")
        subprocess.run(cmd, check=True)
        subprocess.run([str(binary)], check=True, timeout=15)


if __name__ == "__main__":
    main()
