#ifndef __libfac_run_stage_1_hpp__
#define __libfac_run_stage_1_hpp__

extern bool pumps_configured;
extern bool dryer_current_configured;
extern bool washing_current_configured;
extern bool dryer_insert_coin_configured;
extern bool washing_insert_coin_configured;

void fac_run_stage_1_setup();
void fac_run_stage_1_loop();

#endif // __libfac_run_stage_1_hpp__
