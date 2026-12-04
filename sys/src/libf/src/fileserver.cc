#include "9c/error.h"
#include "9c/ipc.h"
#include "9c/namespace.h"
#include "9c/process.h"
#include "errno.h"
#include <array>
#include <cstdint>
#include "f.h"
#include "f/message.h"
#include <span>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <unistd.h>
#include <memory>
#include <optional>
#include <variant>

FileServer::FileServer()
{
    auto _pipeFd = std::array<int, 2>();
    if (p9Pipe(_pipeFd.data()) < 0)
    {
        printf("Failed to create Pipe Channel\r\n");
        pipeFd = std::nullopt;
    }
    else 
    {
        pipeFd = _pipeFd;
        printf("Check Pipe Channel\r\n");
        for (const auto& fd : *pipeFd)
        {
            printf("FD: %ld\r\n", fd);
        }
    }

    procId = std::nullopt;
}

FileServer::~FileServer()
{
    if (auto& ret = *pipeFd; pipeFd.has_value())
    {
        auto closeAll = [](std::array<int, 2>& fdArr) {
            for (auto& fd : fdArr)
                close(fd);
        };

        // fd[0] : For Kerenl side
        // fd[1] : For Server Side
        auto pid = procId.value_or(-1);
        if (pid <= 0)
            closeAll(ret);
        else
            close(ret[1]);
    }
}

void
FileServer::Loop()
{
    while(true)
    {
        FMessage msg{};
        if (!RecieveMessage(msg))
            ;

        if (!ReplyMessage(msg))
            ;
    }
}

bool
FileServer::RecieveMessage(FMessage &msg)
{
    bool ret = true;
    auto fd = (*pipeFd)[1];
    ssize_t n = read(fd, buf.data(), buf.size());

    if (n < 0)
        return false;

    if (n > 0)
    {
        std::span<const uint8_t> raw(buf);
        ret = msg.Unserialize(raw);
    }

    return ret;
}

bool
FileServer::ReplyMessage(FMessage &msg)
{
    bool ret = true;
    auto fd = (*pipeFd)[1];
    FMessage rmsg {};

    if (msg.GetHeader()->type == FMessageType::TWTF)
        return false;

    printf("Get Type : %u\r\n", static_cast<uint32_t>(msg.GetHeader()->type));
    fflush(stdout);

    switch(msg.GetHeader()->type)
    {
    case FMessageType::Tversion:
        rmsg = msg;
        rmsg.GetHeader()->type = FMessageType::Rversion;
        break;

    case FMessageType::Tattach:
        rmsg = FMessage {
            FMessageHeader {
                .size = 20,
                .type = FMessageType::Rattach,
                .tag = msg.GetHeader()->tag
            },
            FRattachBody {
                .qid = {
                    .type = 0x80,
                    .vers = 0,
                    .path = 0
                }
            }
        };
        break;

    case FMessageType::Tclunk:
        rmsg = FMessage {
            FMessageHeader {
                .size = 7,
                .type = FMessageType::Rclunk,
                .tag = msg.GetHeader()->tag
            },
            std::monostate{}
        };
        break;

    case FMessageType::Tauth:
    case FMessageType::Terror:
    case FMessageType::Tflush:
    case FMessageType::Twalk:
    case FMessageType::Topen:
    case FMessageType::Tcreate:
    case FMessageType::Tread:
    case FMessageType::Twrite:
    case FMessageType::Tremove:
    case FMessageType::Tstat:
    case FMessageType::Twstat:
    case FMessageType::Tmax:
    default:
        return false;
    }

    std::span<uint8_t> raw(buf);
    ret = rmsg.Serialize(raw);
    if (ret)
        write(fd, buf.data(), rmsg.GetSize());

    printf("Check ret: %d\n", ret);

    for (size_t i = 0; i < rmsg.GetSize(); ++i)
        printf("%02X ", buf.data()[i]);
    
    printf("\n");

    return ret;
}

int
FileServer::ForkServer()
{
    int ret = 0;

    int pid = p9Rfork(
        P9_RFPROC |
        P9_RFFDG |
        P9_RFNOWAIT
    );
    if (pid < 0)
    {
        printf("Failed to Fork Process");
        return EFAULT;
    }

    if (pid == 0)
    {
        close((*pipeFd)[0]);
        
        Loop();

        close((*pipeFd)[1]);
        exit(0);
    }

    close((*pipeFd)[1]);

    return ret;
}

int
FileServer::Register(FileServerPtr &server)
{
    int ret = 0;

    if (!server)
    {
        printf("Server object not initialized now\r\n");
        return ENODATA;
    }

    ret = server->ForkServer();
    if (ret)
    {
        printf("Failed to Fork Server Process\r\n");
        return ret;
    }

    auto mountId = p9Mount((*server->pipeFd)[0], -1, "/mnt/test", P9_MREPL, "");
    if (mountId < 0)
    {
        int err = errno;
        char errbuf[8096] = {};
    
        p9Rerrstr(errbuf, sizeof(errbuf));
    
        printf(
            "Mount failed: ret=%d, errno=%d, error=%s\n",
            mountId,
            err,
            errbuf
        );
        return EFAULT;
    }

    printf("Mount Success: %d\n", mountId);

    return ret;
}