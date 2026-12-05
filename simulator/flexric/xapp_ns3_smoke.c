/* Based on FlexRIC KPM monitor, OAI Public License 1.1; see LICENSE and NOTICE. */
#include "../../../../src/xApp/e42_xapp_api.h"
#include "../../../../src/util/e.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
static const uint64_t period_ms = 100;
static atomic_uint indications;
static void on_kpm(sm_ag_if_rd_t const* rd)
{
  if (rd && rd->type == INDICATION_MSG_AGENT_IF_ANS_V0 && rd->ind.type == KPM_STATS_V3_0) {
    atomic_fetch_add(&indications, 1);
    printf("KPM_INDICATION format=%d\n", rd->ind.kpm.ind.msg.type);
    fflush(stdout);
  }
}
static
label_info_lst_t fill_kpm_label(void)
{
  label_info_lst_t label_item = {0};

  label_item.noLabel = ecalloc(1, sizeof(enum_value_e));
  *label_item.noLabel = TRUE_ENUM_VALUE;

  return label_item;
}

static
kpm_act_def_format_1_t fill_act_def_frm_1(ric_report_style_item_t const* report_item)
{
  assert(report_item != NULL);

  kpm_act_def_format_1_t ad_frm_1 = {0};

  size_t const sz = report_item->meas_info_for_action_lst_len;

  // [1, 65535]
  ad_frm_1.meas_info_lst_len = sz;
  ad_frm_1.meas_info_lst = calloc(sz, sizeof(meas_info_format_1_lst_t));
  assert(ad_frm_1.meas_info_lst != NULL && "Memory exhausted");

  for (size_t i = 0; i < sz; i++) {
    meas_info_format_1_lst_t* meas_item = &ad_frm_1.meas_info_lst[i];
    // 8.3.9
    // Measurement Name
    meas_item->meas_type.type = NAME_MEAS_TYPE;
    meas_item->meas_type.name = copy_byte_array(report_item->meas_info_for_action_lst[i].name);

    // [1, 2147483647]
    // 8.3.11
    meas_item->label_info_lst_len = 1;
    meas_item->label_info_lst = ecalloc(1, sizeof(label_info_lst_t));
    meas_item->label_info_lst[0] = fill_kpm_label();
  }

  // 8.3.8 [0, 4294967295]
  ad_frm_1.gran_period_ms = period_ms;

  // 8.3.20 - OPTIONAL
  ad_frm_1.cell_global_id = NULL;

#if defined KPM_V2_03 || defined KPM_V3_00
  // [0, 65535]
  ad_frm_1.meas_bin_range_info_lst_len = 0;
  ad_frm_1.meas_bin_info_lst = NULL;
#endif

  return ad_frm_1;
}


int main(int argc, char** argv)
{
  fr_args_t args = init_fr_args(argc, argv);
  init_xapp_api(&args);
  e2_node_arr_xapp_t nodes = {0};
  for (int i=0; i<30; ++i) {
    nodes = e2_nodes_xapp_api();
    if (nodes.len) break;
    free_e2_node_arr_xapp(&nodes);
    sleep(1);
  }
  printf("E2_NODES=%u\n", nodes.len); fflush(stdout);
  int handle = -1;
  for (size_t i=0; i<nodes.len && handle<0; ++i) {
    e2_node_connected_xapp_t* node = &nodes.n[i];
    for (size_t j=0; j<node->len_rf; ++j) {
      sm_ran_function_t* rf = &node->rf[j];
      if (rf->defn.type != KPM_RAN_FUNC_DEF_E) continue;
      kpm_ran_function_def_t* def = &rf->defn.kpm;
      for (size_t k=0; k<def->sz_ric_report_style_list; ++k) {
        ric_report_style_item_t* style = &def->ric_report_style_list[k];
        if (style->act_def_format_type != FORMAT_1_ACTION_DEFINITION) continue;
        kpm_sub_data_t sub = {0};
        sub.ev_trg_def.type = FORMAT_1_RIC_EVENT_TRIGGER;
        sub.ev_trg_def.kpm_ric_event_trigger_format_1.report_period_ms = period_ms;
        sub.sz_ad = 1;
        sub.ad = calloc(1, sizeof(*sub.ad));
        sub.ad->type = FORMAT_1_ACTION_DEFINITION;
        sub.ad->frm_1 = fill_act_def_frm_1(style);
        sm_ans_xapp_t answer = report_sm_xapp_api(&node->id, rf->id, &sub, on_kpm);
        if (answer.success) handle = answer.u.handle;
        free_kpm_sub_data(&sub);
        break;
      }
      if (handle>=0) break;
    }
  }
  for (int i=0; i<30 && !atomic_load(&indications); ++i) sleep(1);
  if (handle>=0) rm_report_sm_xapp_api(handle);
  free_e2_node_arr_xapp(&nodes);
  for (int i=0; i<10 && !try_stop_xapp_api(); ++i) sleep(1);
  if (!atomic_load(&indications)) { fprintf(stderr,"No KPM indication received\n"); return 1; }
  printf("PASS: KPM received\n");
  return 0;
}
