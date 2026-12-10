#include <cstdio>
#include <cstring>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/sync.h"
#include "hardware/sync.h"
#include "LCD_digit.h"
#include "model.h"
#include "context.h"
#include "model/self_test_image.h"
static DigitInference_t inference{};
static mutex_t display_mutex;
static bool redirect=false;
alignas(8) static uint32_t ui_stack[2048];
static void core1_entry(){
 while(true){
  mutex_enter_blocking(&display_mutex);
  if(redirect){mutex_exit(&display_mutex);save_and_disable_interrupts();while(true)__wfe();}
  TP_DrawDigitBoard();
  mutex_exit(&display_mutex);sleep_ms(2);
 }
}
int run_digits(bool standalone){
 System_Init();mutex_init(&display_mutex);sleep_ms(500);
 Digit_Init(SCAN_DIR_DFT,&inference);
 Model model;
 if(!model.setup()){printf("HA3_MODEL_ERROR\n");while(true)tight_loop_contents();}
 int control=model.set_input_image(self_test_image)?model.predict():-1;
 printf("HA3_OFFICIAL_TEMPLATE_READY,model_bytes=19064,arena_used=%u,control_8=%d\n",unsigned(model.interpreter->arena_used_bytes()),control);
 if(standalone)Digit_TestBegin();
 multicore_launch_core1_with_stack(core1_entry,ui_stack,sizeof(ui_stack));
 int attempts=0;
 while(true){
  uint32_t flag=multicore_fifo_pop_blocking();if(flag!=MULTICORE_RUN_INFERENCE_FLAG)continue;
  mutex_enter_blocking(&display_mutex);
  if(standalone){
   bool complete=true;
   for(int i=0;i<DIGIT_INPUT_COUNT;i++){
    if(inference.UserInputs[i].ExpectedDigit=='-')continue;
    bool ink=false;for(auto v:inference.UserInputs[i].InputData)ink|=v!=0;complete&=ink;
   }
   if(!complete){inference.state=DEFAULT;printf("HA3_TEST_MISSING_DRAWING\n");mutex_exit(&display_mutex);continue;}
  }
  bool authenticated=true;
  for(int i=0;i<DIGIT_INPUT_COUNT;i++){
   if(standalone&&inference.UserInputs[i].ExpectedDigit=='-')continue;
   bool ink=false;for(auto v:inference.UserInputs[i].InputData)ink|=v!=0;
   uint64_t start=time_us_64();
   int result=ink&&model.set_input_image(inference.UserInputs[i].InputData)?model.predict():-1;
   unsigned latency=time_us_64()-start;
   inference.UserInputs[i].PredictedDigit=result<0?UNKNOWN_PREDICTION:result;
   int expected=inference.UserInputs[i].ExpectedDigit-'0';
   authenticated&=result==expected;
   printf("HA3_DIGIT,box=%d,expected=%d,predicted=%d,latency_us=%u\n",i,expected,result,latency);
   if(standalone&&ink){
    printf("HA3_SAMPLE,%d,%d,%d,%u,%d\n",++attempts,expected,result,latency,result==expected);
    printf("HA3_PIXELS,%d,",attempts);for(int p=0;p<784;p++)printf("%u%s",inference.UserInputs[i].InputData[p],p==783?"\n":",");
   }
  }
  inference.state=DEFAULT;TP_DrawPredictedResult();
  if(standalone){Digit_TestFinish(attempts);if(attempts==50)printf("HA3_TEST_COMPLETE,50\n");}
  if(authenticated&&!standalone){
   inference.state=SUCCESS;redirect=true;TP_DrawSuccess();
   mutex_exit(&display_mutex);sleep_ms(3000);multicore_reset_core1();jump_to_image(APP2_OFFSET);
  }
  mutex_exit(&display_mutex);
 }
}
#ifndef HA3_STANDALONE
int main(){return run_digits(false);}
#endif
