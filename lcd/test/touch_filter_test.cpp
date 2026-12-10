#include "touch_filter.h"
constexpr bool check_filter(){
    TouchFilter f{};
    if(touch_accept(&f,100,100,1,1))return false; // one noise sample
    if(!touch_accept(&f,102,101,1,1))return false; // confirmed contact
    if(touch_accept(&f,400,250,1,1))return false; // isolated jump
    if(!touch_accept(&f,105,104,1,1))return false; // original stroke resumes
    if(touch_accept(&f,105,104,0,1))return false; // invalid ADC not replayed
    if(touch_accept(&f,0,0,0,0))return false; // release
    if(touch_accept(&f,300,150,1,1))return false; // next letter needs confirmation
    if(!touch_accept(&f,301,150,1,1))return false;
    if(touch_accept(&f,0,0,0,0))return false;
    if(touch_accept(&f,200,100,1,1))return false; // single transient tap
    if(touch_accept(&f,0,0,0,0))return false;
    return true;
}
static_assert(check_filter(),"Touch filter regression test failed");
