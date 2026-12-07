#ifndef HTTP_CLIENT_REQUEST_HPP
#define HTTP_CLIENT_REQUEST_HPP

#include <string>
#include <map>
#include <memory>
#include <vector>

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "pico/async_context.h"

#include "lwip/apps/httpd.h"
#include "lwip/altcp_tls.h"
#include "lwip/apps/sntp.h"
#include "lwip/dns.h"
#include "lwip/ip_addr.h"
#include "lwip/altcp.h"
#include "lwip/pbuf.h"

// Set from CMake (-DAW_SERVER_HOST=<VM IP> -DAW_SERVER_PORT=<port>)
#ifndef AW_SERVER_HOST
#define AW_SERVER_HOST "localhost"
#endif
#ifndef AW_SERVER_PORT
#define AW_SERVER_PORT 5001
#endif

const char HOST[] = AW_SERVER_HOST;
const char URL_REQUEST[] = "/api/v1/air_writing";
const int PORT = AW_SERVER_PORT;


typedef struct ResponseCtx {
    char body[1024];
    size_t len;
    bool ok;
} ResponseCtx;

typedef struct ResponseDataStr {
    char *y;
    bool status_ok;
    int http_status;     // 0 if no status line was received
    char error[32];      // "error" code of a JSON error reply, e.g. "character_too_large"
} ResponseDataStr;

// Outcome of HttpRequest::post_ex(): never blocks longer than the configured timeouts.
struct HttpResult {
    enum Reason {
        kOk = 0,
        kDnsFailed,
        kDnsTimeout,
        kConnectFailed,
        kConnectTimeout,
        kResponseTimeout,
        kConnectionReset,   // connection dropped / aborted by the peer
        kBadResponse,       // no HTTP status line, or the body is shorter than Content-Length
    };
    Reason reason = kOk;
    int http_status = 0;    // valid when a status line was received
    int lwip_err = 0;
    const char *body = nullptr;  // points into the HttpRequest object; valid while it lives
    size_t body_len = 0;
    bool truncated = false;      // response did not fit the receive buffer
};

typedef struct {
    const char *url;
    const char *host;
    const char *ctype;
    const char *body;
    size_t body_len;
    size_t sent_offset;   // how many body bytes have been queued
    bool   header_queued; // header was successfully queued

    // tcp
    struct altcp_pcb *pcb;

    // result/flow
    volatile bool complete;
    volatile bool resolved;
    volatile bool connected;
    err_t result;

    ip_addr_t addr;
    uint16_t port;

    ResponseCtx *resp;

    // post_ex(): extra request header lines ("Name: value\r\n"...) and bytes acknowledged by the peer
    const char *extra_headers;
    size_t acked;
} PostState;


class HttpRequest {
public:
    HttpRequest(const std::string& url);
    HttpRequest(const std::string& url, const std::string& host, uint16_t port);
    ~HttpRequest();

    // Bounded variant of post(): DNS + TCP connect must finish within connect_ms and the complete
    // exchange within total_ms (both measured from the call). Takes the lwIP lock around every raw
    // API call, so it is safe to run on a core other than the one that owns the cyw43 async context.
    // Reports the HTTP status and the response body; it does not interpret the body.
    // The request body set with set_body*() must stay valid until the call returns. The blocking
    // wait cannot be interrupted: a cancel request can only take effect after it returns.
    void set_timeouts(uint32_t connect_ms, uint32_t total_ms) { connect_timeout_ms_ = connect_ms; total_timeout_ms_ = total_ms; }
    void set_extra_headers(const char* header_lines) { extra_headers_ = header_lines ? header_lines : ""; }
    HttpResult post_ex();

    void set_body(const uint8_t* data, size_t len);
    // void set_body_binary(const std::vector<uint8_t>& data);
    void set_body_binary(const uint8_t* data, size_t len);
    void set_body_raw(const char* data, size_t len);
    void reinitialize();

    std::string get_body() const;

    ResponseDataStr post();
    ResponseDataStr get();

private:
    // Backing storage that will stay alive
    std::string url_;
    std::string host_;
    std::string ctype_;
    std::string body_;     // holds JSON payload
    std::vector<uint8_t> body_bin_; // holds binary payload
    std::vector<uint8_t> raw_body_;

    ResponseCtx ctx_{};    // persistent response buffer
    PostState   st_{};     // persistent state

    async_context_t* ctx = nullptr;
    uint32_t connect_timeout_ms_ = 10000;
    uint32_t total_timeout_ms_ = 20000;
    std::string extra_headers_;

    void parse_response_data(const char *json, size_t len, ResponseDataStr *out);
};

#endif // HTTP_CLIENT_REQUEST_HPP
