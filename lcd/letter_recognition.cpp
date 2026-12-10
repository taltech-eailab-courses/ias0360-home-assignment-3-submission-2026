#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <vector>
#include <string>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "pico/multicore.h"
#include "pico/sync.h"
#include "hardware/sync.h"
#include "LCD_letter.h"
#include "request.hpp"
#include "sd_card_wrapper.hpp"
#include "context.h"
#include "../lab_3.1/wifi_credentials.h"
static OCR_Inference inference{};
static mutex_t display_mutex;
alignas(8) static uint32_t ui_stack[2048];
static bool exiting=false;
static void core1_entry(){
 while(true){
  mutex_enter_blocking(&display_mutex);
  if(exiting){mutex_exit(&display_mutex);save_and_disable_interrupts();while(true)__wfe();}
  TP_DrawBoard();mutex_exit(&display_mutex);sleep_ms(2);
 }
}
static bool wifi_ready=false;
static bool connect_wifi(){
 if(!wifi_ready){if(cyw43_arch_init())return false;wifi_ready=true;cyw43_arch_enable_sta_mode();}
 return cyw43_arch_wifi_connect_timeout_ms(WIFI_SSID,WIFI_PASSWORD,CYW43_AUTH_WPA2_AES_PSK,30000)==0;
}
struct TransferStats { unsigned attempted=0,failed=0;uint64_t elapsed_us=0; };
static bool upload_from_sd(SD_CardWrapper& card,size_t chunk,unsigned delay_ms,std::string& result,TransferStats& stats){
 const char* name="ha3_253427.bin";
 const size_t count=(DATA_SIZE+chunk-1)/chunk;
 char id[64];snprintf(id,sizeof(id),"id_253427_%llu",time_us_64());
 uint64_t start=time_us_64();
 for(size_t i=0;i<count;i++){
  std::vector<uint8_t> part;size_t length=std::min(chunk,size_t(DATA_SIZE)-i*chunk);
  if(!card.readChunkedFile(name,part,chunk,i*chunk)||part.size()!=length){result="SD read failed";stats.elapsed_us=time_us_64()-start;return false;}
  std::string csv;for(size_t j=0;j<length;j++){if(j)csv+=',';csv+=std::to_string(part[j]);}
  std::string body="{\"x\":\""+csv+"\",\"request_id\":\""+id+"\",\"packet_index\":"+std::to_string(i)+",\"total_packets\":"+std::to_string(count)+"}";
  HttpRequest request("/api/v1/ocr_chunked");request.set_body_raw(body.c_str(),body.size());ResponseDataStr response=request.post();
  stats.attempted++;
  bool ok=response.status_ok&&response.y;if(ok)result=response.y;else result="HTTP failed";free(response.y);
  printf("HA3_OCR_PACKET,%u,%u,%s\n",unsigned(i+1),unsigned(count),ok?"OK":"FAILED");if(!ok){stats.failed++;stats.elapsed_us=time_us_64()-start;return false;}
  if(i+1<count){absolute_time_t until=make_timeout_time_ms(delay_ms);while(!time_reached(until)){cyw43_arch_poll();sleep_ms(1);}}
 }
 stats.elapsed_us=time_us_64()-start;
 printf("HA3_OCR_RESULT,%llu,%s\n",stats.elapsed_us/1000,result.c_str());return true;
}
static bool send_drawing(std::string& result){
 SD_CardWrapper card;
 const char* name="ha3_253427.bin";
 if(!card.isMounted()){result="SD mount failed";return false;}
 if(!card.writeFile(name,inference.data,DATA_SIZE)){result="SD write failed";return false;}
 std::vector<uint8_t> verify;
 if(!card.readFile(name,verify)||verify.size()!=DATA_SIZE||memcmp(verify.data(),inference.data,DATA_SIZE)){result="SD verify failed";return false;}
 if(!connect_wifi()){result="Wi-Fi connection failed";return false;}
 // Fastest mean in the recorded 36-run physical-board experiment.
 TransferStats stats;return upload_from_sd(card,2048,0,result,stats);
}
#ifndef HA3_BENCHMARK
int main(){
 System_Init();mutex_init(&display_mutex);sleep_ms(500);Letter_Init(SCAN_DIR_DFT,&inference);
 multicore_launch_core1_with_stack(core1_entry,ui_stack,sizeof(ui_stack));
 printf("HA3_OFFICIAL_OCR_READY\n");
 while(true){
  while(!multicore_fifo_rvalid()){if(wifi_ready)cyw43_arch_poll();sleep_ms(1);}
  uint32_t flag=multicore_fifo_pop_blocking();
  mutex_enter_blocking(&display_mutex);
  if(flag==CORE1_EXIT_FLAG){exiting=true;inference.state=SUCCESS;mutex_exit(&display_mutex);sleep_ms(20);multicore_reset_core1();if(wifi_ready)cyw43_arch_deinit();jump_to_image(APP1_OFFSET);}
  if(flag==OCR_MULTICORE_RUN_INFERENCE_FLAG){
   std::string result;send_drawing(result);
   free(inference.response);inference.response=static_cast<char*>(malloc(result.size()+1));if(inference.response)memcpy(inference.response,result.c_str(),result.size()+1);
   inference.state=DEFAULT;
  }
  mutex_exit(&display_mutex);
 }
}
#else
static void bench_status(const char* line){GUI_DrawRectangle(0,100,479,145,WHITE,DRAW_FULL,DOT_PIXEL_1X1);GUI_DisString_EN(12,110,line,&Font16,WHITE,BLACK);}
int main(){
 System_Init();sleep_ms(1000);LCD_Init(SCAN_DIR_DFT,1000);LCD_SetBackLight(1000);LCD_Clear(WHITE);TP_DrawHeader();
 // USB host starts the experiment explicitly, after its log is open.
 bench_status("SD experiment: waiting for laptop");
 while(getchar_timeout_us(10000)!='b')sleep_ms(1);
 printf("HA3_BENCHMARK_BEGIN\n");
 SD_CardWrapper card;std::vector<uint8_t> source;
 if(!card.isMounted()||!card.readFile("ha3_253427.bin",source)||source.size()!=DATA_SIZE){printf("HA3_BENCHMARK_ERROR,SD image missing\n");bench_status("SD image missing");while(true)tight_loop_contents();}
 uint32_t hash=2166136261u;for(auto v:source){hash^=v;hash*=16777619u;}
 printf("HA3_BENCHMARK_IMAGE,%u,%08lx\n",unsigned(source.size()),(unsigned long)hash);
 printf("HA3_BENCHMARK_PIXELS,");for(size_t i=0;i<source.size();i++)printf("%u%s",source[i],i+1==source.size()?"\n":",");
 bench_status("Connecting to Wi-Fi...");
 if(!connect_wifi()){printf("HA3_BENCHMARK_ERROR,WiFi failed\n");bench_status("Wi-Fi failed");while(true)tight_loop_contents();}
 const unsigned sizes[]={256,512,1024,2048},delays[]={0,20,100};
 unsigned runs=0;
 for(unsigned repeat=1;repeat<=3;repeat++)for(unsigned k=0;k<4;k++)for(unsigned j=0;j<3;j++){
  unsigned size=sizes[(k+repeat-1)%4],delay=delays[(j+repeat-1)%3];
  char text[64];snprintf(text,sizeof(text),"Run %u/36: %u bytes, delay %u ms",++runs,size,delay);bench_status(text);
  std::string result;TransferStats stats;bool ok=upload_from_sd(card,size,delay,result,stats);
  for(char& c:result)if(c=='\n'||c=='\r'||c=='\t')c=' ';
  printf("HA3_BENCHMARK_RESULT\t%u\t%u\t%u\t%llu\t%u\t%u\t%d\t%s\n",size,delay,repeat,stats.elapsed_us,stats.attempted,stats.failed,ok,result.c_str());
  absolute_time_t pause=make_timeout_time_ms(300);while(!time_reached(pause)){cyw43_arch_poll();sleep_ms(1);}
 }
 std::vector<uint8_t> after;bool unchanged=card.readFile("ha3_253427.bin",after)&&source==after;
 printf("HA3_BENCHMARK_COMPLETE,36,image_unchanged=%d\n",unchanged);
 bench_status("Experiment complete. Saved on laptop.");
 while(true){cyw43_arch_poll();sleep_ms(5);}
}
#endif
