#ifndef OCR_PIPELINE_HPP
#define OCR_PIPELINE_HPP

#include <cstddef>
#include <cstdint>

#include "request.hpp"
#include "sd_card_wrapper.hpp"

#ifndef OCR_CHUNK_SIZE
#define OCR_CHUNK_SIZE 1024
#endif

#ifndef OCR_CHUNK_DELAY_MS
#define OCR_CHUNK_DELAY_MS 100
#endif

#ifndef OCR_STUDENT_ID
#define OCR_STUDENT_ID "student"
#endif

static constexpr char OCR_DATA_FILENAME[] = "letter_ocr.bin";

struct OcrUploadSummary {
    uint32_t request_count;
    uint32_t failed_requests;
    uint64_t request_time_us;
    uint64_t transfer_time_us;
    char* response;
};

bool preprocess_letter(const uint8_t* raw_data, uint8_t* output);
bool save_letter_to_sd(SD_CardWrapper& sd_card, const char* filename,
                       const uint8_t* data, size_t size);
bool upload_letter_from_sd(SD_CardWrapper& sd_card, HttpRequest& request,
                           const char* filename, size_t image_size,
                           size_t chunk_size, uint32_t delay_ms,
                           const char* student_id, OcrUploadSummary* summary);

#endif
