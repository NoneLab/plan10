#ifndef __F_H
#define __F_H

#include "f/message.h"

#include <array>
#include <memory>
#include <optional>
#include <type_traits>

class FileServer;

using FileServerPtr = std::unique_ptr<FileServer>;

struct FileServer
{
private:
    std::array<uint8_t, 0x2000> buf;
    std::optional<std::array<int, 2>> pipeFd;
    std::optional<int> procId;

    int ForkServer();
    void Loop();

    bool RecieveMessage(FMessage& msg);
    bool ReplyMessage(FMessage& msg);

protected:
    virtual void Run() = 0;

public:
    FileServer();
    ~FileServer();

    template<typename FST>
    static FileServerPtr
    Init()
    {
        auto ret = static_cast<FileServerPtr>(nullptr);
        
        if constexpr (std::is_base_of_v<FileServer, FST>) 
            ret = std::move(std::make_unique<FST>());
    
        return ret;
    }

    static int Register(FileServerPtr& server);
};

#endif