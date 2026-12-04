#include "Thread.h"
#include "MemoryManager.h"

#include "LocalPipe.h"
#include <thread>
#include <chrono>
#include <atomic>
#include <mutex>
#include <vector>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <algorithm>

// 建议：放在某个 .cpp 做定义；头文件只 extern 声明
extern uint32_t usb_in_cb;                     // guest: void usb_in(uint8_t* buf, uint32_t len) 之类
extern void(*usb_out_cb)(void* dat, size_t sz);// host: guest->host OUT 时调用这个
void dump_hex(const void* data, size_t size)
{
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    const size_t bytes_per_line = 16;

    for (size_t offset = 0; offset < size; offset += bytes_per_line)
    {
        // 1) 打印偏移地址
        printf("%08zx  ", offset);

        // 2) 打印十六进制字节（分两组，每组8字节）
        for (size_t i = 0; i < bytes_per_line; ++i)
        {
            if (i == 8) printf(" ");               // 中间多一个空格分隔

            if (offset + i < size)
                printf("%02x ", bytes[offset + i]);
            else
                printf("   ");                     // 不足的位置用空格填充
        }

        // 3) 打印 ASCII 可见字符
        printf(" |");
        for (size_t i = 0; i < bytes_per_line && (offset + i) < size; ++i)
        {
            uint8_t ch = bytes[offset + i];
            printf("%c", isprint(ch) ? ch : '.');
        }
        printf("|\n");
    }
}
#define TRANSPARENT

namespace {

    struct HpInterOp;
    static HpInterOp* g_hp = nullptr;

    struct HpInterOp
    {
        std::thread worker;
        LocalPipeServer pipe;

        Thread* guestThread;
        VirtPtr usb_buf = 0; // guest内存地址(至少64字节)

        std::atomic_bool stop{ false };
        std::atomic_bool connected{ false };
        std::mutex io_mtx; // 保护 pipe 写 + 重连

        // guest->pipe 重组缓存（基于 seq 与 “最后一包<63” 结束）
        std::mutex assemble_mtx;
        std::vector<uint8_t> assemble;
        uint8_t lastSeq = 0xFF;

        HpInterOp()
        {
            g_hp = this;

#ifdef TRANSPARENT
            pipe.Create("primu");
#else
            pipe.Create("hp89");
#endif

            usb_out_cb = &HpInterOp::usb_in;

            worker = std::thread(&HpInterOp::handle, this);
        }

        ~HpInterOp()
        {
            stop = true;

            {
                std::lock_guard<std::mutex> lk(io_mtx);
                pipe.Close();
            }

            if (worker.joinable()) worker.join();
            g_hp = nullptr;
        }

        // ========== guest -> pipe ==========
        // guest 调用 usb_out_cb(dat, sz) 时会进来
        static void usb_in(void* dat, size_t sz)
        {
            if (!g_hp) return;
            g_hp->fromGuestUsbPacket(dat, sz);
        }

        void fromGuestUsbPacket(void* dat, size_t sz)
        {
            printf("from Device\n");
            dump_hex(dat, sz);
            if (!dat || sz == 0) return;
#ifdef TRANSPARENT
            writePipe(dat,sz);
#else
            writePipe((char*)dat + 1, sz - 1);
#endif // TRANSPARENT
            //const uint8_t* p = reinterpret_cast<const uint8_t*>(dat);
            //uint8_t seq = p[0];
            //const uint8_t* payload = (sz > 1) ? (p + 1) : nullptr;
            //size_t payLen = (sz > 1) ? (sz - 1) : 0;

            //{
            //    std::lock_guard<std::mutex> lk(assemble_mtx);

            //    // seq==0 视为新消息开始（简单策略）
            //    if (seq == 0 || lastSeq == 0xFF || uint8_t(lastSeq + 1) != seq) {
            //        assemble.clear();
            //    }
            //    lastSeq = seq;

            //    if (payload && payLen) {
            //        assemble.insert(assemble.end(), payload, payload + payLen);
            //    }

            //    // 结束条件：最后一包 payload < 63
            //    if (payLen < 63) {
            //        // 一次性写到 pipe
            //        writePipe(assemble.data(), assemble.size());
            //        assemble.clear();
            //        lastSeq = 0xFF;
            //    }
            //}
        }

        bool writePipe(const void* data, size_t len)
        {
            if (!data || len == 0) return true;

            std::lock_guard<std::mutex> lk(io_mtx);

            if (!pipe.IsOpen() || !connected.load()) {
                return false;
            }

            if (!pipe.Write(data, len)) {
                connected = false;
                return false;
            }
            return true;
        }

        // ========== pipe -> guest ==========
        void usb_out(void* dat, size_t sz)
        {
            if (!dat || sz == 0) return;
            if (!usb_in_cb) return;

            if (!usb_buf) {
                // 分配 64 字节 guest buffer
                sMemoryManager->DyanmicAlloc(&usb_buf, 64);
            }
#ifdef TRANSPARENT
            memcpy(__GET(char*, usb_buf), dat, 64);
            printf("from Host\n");
            dump_hex(dat,64);
            // 调 guest 回调：参数按 (bufPtr, len) 传入
            // ExecuteCustomCode 的真实签名你项目里是什么就换成什么
            if (!guestThread)
                guestThread = new Thread(0, 0, 0, 0x1000);
            guestThread->ExecuteCustomCode(usb_in_cb, usb_buf, 64);
            return;
#endif // TRANSPARENT


            const uint8_t* src = reinterpret_cast<const uint8_t*>(dat);
            uint8_t seq = 0;

            size_t off = 0;
            while (off < sz) {
                size_t chunk = std::min<size_t>(63, sz - off);

                uint8_t pkt[64]; // todo
                pkt[0] = seq++;
                std::memcpy(pkt + 1, src + off, chunk);

                // 可选：尾部清零，避免 guest 读到脏数据
                if (chunk < 63) {
                    std::memset(pkt + 1 + chunk, 0, 63 - chunk);
                }

                size_t pktLen = 1 + chunk;

                // 写入 guest 内存：用你项目里实际的“写 guest 内存”接口替换这里
                // 例：sMemoryManager->WriteGuestMemory(usb_buf, pkt, pktLen);
                memcpy(__GET(char*,usb_buf), pkt, pktLen); // <- 如果没有这个函数，请替换成你已有的
                printf("from Host\n");
                dump_hex(pkt, pktLen);
                // 调 guest 回调：参数按 (bufPtr, len) 传入
                // ExecuteCustomCode 的真实签名你项目里是什么就换成什么
                if (!guestThread)
                    guestThread = new Thread(0, 0, 0, 0x1000);
                guestThread->ExecuteCustomCode(usb_in_cb, usb_buf, pktLen);

                off += chunk;
            }
        }

        void handle()
        {
            if (!pipe.IsOpen()) return;

            std::vector<uint8_t> buf(0x1000);

            while (!stop.load()) {

                if (!connected.load()) {
                    // Blocks until a client connects on Windows; polls on POSIX.
                    if (pipe.PollConnect()) {
                        connected = true;
                    }
                    else {
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                        continue;
                    }
                }

                int bytesRead = pipe.Read(buf.data(), buf.size());
                if (bytesRead < 0) {
                    connected = false;
                    continue;
                }
                if (bytesRead == 0) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    continue;
                }

                usb_out(buf.data(), (size_t)bytesRead);
            }
        }
    };

    HpInterOp _g;

} // namespace