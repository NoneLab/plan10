#ifndef __F_MESSAGE_H
#define __F_MESSAGE_H

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include <third_party/bitcoin/serialize.h>

constexpr std::string_view VERSION9P = "9P2000";

enum class FMessageType : uint8_t
{
    TWTF = 0,

	Tversion =	100,
	Rversion,
	
    Tauth =		102,
	Rauth,
	
    Tattach =	104,
	Rattach,
	
    Terror =	106,	/* illegal */
	Rerror,
	
    Tflush =	108,
	Rflush,
	
    Twalk =		110,
	Rwalk,
	
    Topen =		112,
	Ropen,
	
    Tcreate =	114,
	Rcreate,
	
    Tread =		116,
	Rread,
	
    Twrite =	118,
	Rwrite,
	
    Tclunk =	120,
	Rclunk,
	
    Tremove =	122,
	Rremove,
	
    Tstat =		124,
	Rstat,
	
    Twstat =	126,
	Rwstat,

	Tmax,
};

struct FVersionBody
{
    uint32_t size;
    std::string_view version;

    SERIALIZE_METHODS(FVersionBody, obj)
    {
        READWRITE(
            obj.size,
            obj.version
        );
    }
};

struct FTattachBody
{
    uint32_t fid;
    uint32_t afid;

    std::string uname;
    std::string aname;

    SERIALIZE_METHODS(FTattachBody, obj)
    {
        READWRITE(
            obj.fid,
            obj.afid,
            obj.uname,
            obj.aname
        );
    }
};

struct FQid
{
    uint8_t type;
    uint32_t vers;
    uint64_t path;

    SERIALIZE_METHODS(FQid, obj)
    {
        READWRITE(
            obj.type,
            obj.vers,
            obj.path
        );
    }
};

struct FRattachBody
{
    FQid qid;

    SERIALIZE_METHODS(FRattachBody, obj)
    {
        READWRITE(obj.qid);
    }
};

struct FTclunkBody
{
    uint32_t fid;

    SERIALIZE_METHODS(FTclunkBody, obj)
    {
        READWRITE(obj.fid);
    }
};

using FMessageBody = std::variant<
    std::monostate, 
    FVersionBody,
    FTattachBody,
    FRattachBody,
    FTclunkBody
>;

struct FMessageHeader
{
    uint32_t size;
    FMessageType type;
    uint16_t tag;

    SERIALIZE_METHODS(FMessageHeader, obj)
    {
        READWRITE(
            obj.size,
            obj.type,
            obj.tag
        );
    }
};

struct FMessage
{
private:
    FMessageHeader header;
    FMessageBody body;
    size_t size {0};

public:
    FMessage() = default;

    FMessage(FMessageHeader header, FMessageBody body)
        : header(std::move(header)),
        body(std::move(body))
    {
    }

    FMessageHeader* GetHeader() { return &header; }

    template<typename T>
    T* GetBody()
    {
        return std::get_if<T>(&body);
    }

    const size_t& GetSize() const { return size; } 

    bool Unserialize(std::span<const uint8_t>& raw)
    {
        auto origSize = raw.size();

        if (!header.Unserialize(raw))
            return false;

        switch(header.type)
        {
        case FMessageType::Tversion: body.emplace<FVersionBody>(); break;
        case FMessageType::Tattach: body.emplace<FTattachBody>(); break;
        case FMessageType::Tclunk: body.emplace<FTclunkBody>(); break;
        default:
            return false;
        };

        return std::visit([&](auto& value) -> bool {
            using T = std::remove_cvref_t<decltype(value)>;

            if constexpr (std::is_same_v<T, std::monostate>) 
                return true;
            else
            {
                bool ret = value.Unserialize(raw);
                this->size = origSize - raw.size(); 
                return ret;
            }
        }, body);
    }

    bool Serialize(std::span<uint8_t>& raw)
    {
        auto origSize = raw.size();

        if (!header.Serialize(raw))
            return false;

        return std::visit([&](auto& value) -> bool {
            using T = std::remove_cvref_t<decltype(value)>;

            if constexpr (std::is_same_v<T, std::monostate>) 
            {
                this->size = origSize - raw.size();
                return true;
            }
            else
            {
                bool ret = value.Serialize(raw);
                this->size = origSize - raw.size(); 
                return ret;
            }
        }, body);
    }
};

#endif