#include "ocr_pipeline.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "LCD_letter.h"
#include "pico/rand.h"
#include "pico/stdlib.h"

bool preprocess_letter(const uint8_t* raw_data, uint8_t* output)
{
    if (raw_data == nullptr || output == nullptr) return false;

    for (int y = 0; y < RESULT_H; ++y) {
        const int y_start = y * BOX_H / RESULT_H;
        const int y_end = (y + 1) * BOX_H / RESULT_H;
        for (int x = 0; x < RESULT_W; ++x) {
            const int x_start = x * BOX_W / RESULT_W;
            const int x_end = (x + 1) * BOX_W / RESULT_W;
            bool ink = false;
            for (int source_y = y_start; source_y < y_end && !ink; ++source_y) {
                for (int source_x = x_start; source_x < x_end; ++source_x) {
                    if (raw_data[source_y * BOX_W + source_x] != 0) {
                        ink = true;
                        break;
                    }
                }
            }
            output[y * RESULT_W + x] = ink ? 1 : 0;
        }
    }
    return true;
}

bool save_letter_to_sd(SD_CardWrapper& sd_card, const char* filename,
                       const uint8_t* data, size_t size)
{
    if (!sd_card.isMounted() || filename == nullptr || data == nullptr || size == 0) {
        return false;
    }
    if (!sd_card.clearFile(filename) || !sd_card.writeFile(filename, data, size)) {
        return false;
    }
    return sd_card.getFileSize(filename) == size;
}

bool upload_letter_from_sd(SD_CardWrapper& sd_card, HttpRequest& request,
                           const char* filename, size_t image_size,
                           size_t chunk_size, uint32_t delay_ms,
                           const char* student_id, OcrUploadSummary* summary)
{
    if (summary == nullptr) return false;
    *summary = {};
    if (!sd_card.isMounted() || filename == nullptr || student_id == nullptr ||
        image_size == 0 || chunk_size == 0 ||
        sd_card.getFileSize(filename) != image_size) {
        return false;
    }

    const size_t total_chunks = (image_size + chunk_size - 1) / chunk_size;
    char request_id[64];
    snprintf(request_id, sizeof(request_id), "%s_%08lx", student_id,
             static_cast<unsigned long>(get_rand_32()));
    const uint64_t transfer_start = time_us_64();

    for (size_t packet_index = 0; packet_index < total_chunks; ++packet_index) {
        const size_t offset = packet_index * chunk_size;
        const size_t chunk_length =
            image_size - offset < chunk_size ? image_size - offset : chunk_size;
        std::vector<uint8_t> chunk;
        if (!sd_card.readChunkedFile(filename, chunk, chunk_length, offset) ||
            chunk.size() != chunk_length) {
            request.reinitialize();
            summary->transfer_time_us = time_us_64() - transfer_start;
            return false;
        }

        std::string body;
        body.reserve(chunk_length * 4 + 128);
        body.append("{\"request_id\":\"");
        body.append(request_id);
        body.append("\",\"packet_index\":");
        body.append(std::to_string(packet_index));
        body.append(",\"total_packets\":");
        body.append(std::to_string(total_chunks));
        body.append(",\"x\":\"");
        for (size_t i = 0; i < chunk.size(); ++i) {
            body.append(std::to_string(static_cast<unsigned>(chunk[i])));
            if (offset + i + 1 < image_size) body.push_back(',');
        }
        body.append("\"}");

        request.set_body_raw(body.c_str(), body.size());
        const uint64_t request_start = time_us_64();
        ResponseDataStr response = request.post();
        summary->request_time_us += time_us_64() - request_start;
        ++summary->request_count;

        // An empty OCR text is still a valid HTTP answer, not a failed request.
        const bool succeeded = response.status_ok && response.y != nullptr;
        if (!succeeded) {
            ++summary->failed_requests;
        } else if (packet_index + 1 == total_chunks &&
                   summary->failed_requests == 0) {
            summary->response = response.y;
            response.y = nullptr;
        }
        if (response.y != nullptr) free(response.y);

        printf("Chunk %u/%u: %zu bytes, %llu us, %s\n",
               static_cast<unsigned>(packet_index + 1),
               static_cast<unsigned>(total_chunks), chunk_length,
               static_cast<unsigned long long>(time_us_64() - request_start),
               succeeded ? "ok" : "failed");

        request.reinitialize();
        if (delay_ms > 0 && packet_index + 1 < total_chunks) {
            sleep_ms(delay_ms);
        }
    }

    summary->transfer_time_us = time_us_64() - transfer_start;
    return summary->failed_requests == 0 && summary->response != nullptr;
}
