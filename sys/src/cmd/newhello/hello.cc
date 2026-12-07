#include "9c/ipc.h"
#include "f.h"
#include <stdio.h>
#include <unistd.h>

class TestCPP
{
public:
    TestCPP()
    {
        printf("Hello C++\r\n");
    }

    ~TestCPP()
    {
        printf("Bye C++\r\n");
    }
};

TestCPP t;

class TestFileServer : public FileServer
{
protected:
    void Run() override
    {

    }
};

extern "C"
int main(void)
{
    auto fs = FileServer::Init<TestFileServer>();
    if (!fs)
    {
        printf("Failed to get Fileserver Object");
        return 1;
    }

    auto ret = FileServer::Register(fs);
    if (ret)
    {
        printf("Failed to Regsiter Fileserver : %ld\r\n", ret);
        return ret;
    }

    return 0;
}