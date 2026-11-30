#ifndef FUEL_BLEND_H
#define FUEL_BLEND_H

/* Header-only blend math shared by the plugin and the host test. Given the tank
 * state and a target ethanol percent, returns the liters of E85 and pump gas to
 * add. Pump "E85" is seasonal (51-85); pump gas is usually E10. */

enum fuel_blend_outcome { FUEL_BLEND_BOTH, FUEL_BLEND_ALL_PUMP, FUEL_BLEND_ALL_E85, FUEL_BLEND_TANK_FULL };

struct fuel_blend_input {
    double tank_capacity_l, current_fuel_l, current_ethanol_pct,
           target_ethanol_pct, e85_ethanol_pct, pump_ethanol_pct;
};
struct fuel_blend_result {
    enum fuel_blend_outcome outcome;
    double e85_liters, pump_liters, resulting_ethanol_pct;
};

static struct fuel_blend_result fuel_blend(struct fuel_blend_input in) {
    double tank=in.tank_capacity_l;
    double current=in.current_fuel_l<tank ? in.current_fuel_l : tank;
    double space=tank-current;
    if (space<0) space=0;
    double e_cur=in.current_ethanol_pct/100.0, e_tgt=in.target_ethanol_pct/100.0;
    double e_e85=in.e85_ethanol_pct/100.0, e_pump=in.pump_ethanol_pct/100.0;
    double current_ethanol_l=current*e_cur;
    struct fuel_blend_result r;

    if (space<=0.25) {
        r.outcome=FUEL_BLEND_TANK_FULL; r.e85_liters=0; r.pump_liters=0;
        r.resulting_ethanol_pct=in.current_ethanol_pct; return r;
    }
    double denom=e_e85-e_pump;
    if (denom<0.0001 && denom>-0.0001) {
        r.outcome=FUEL_BLEND_ALL_PUMP; r.e85_liters=0; r.pump_liters=space;
        r.resulting_ethanol_pct=(current_ethanol_l+space*e_pump)/tank*100.0; return r;
    }
    /* (current_ethanol_l + x*e_e85 + (space-x)*e_pump) / tank = e_tgt */
    double x=(tank*e_tgt-current_ethanol_l-space*e_pump)/denom;
    if (x<=0) {
        r.outcome=FUEL_BLEND_ALL_PUMP; r.e85_liters=0; r.pump_liters=space;
        r.resulting_ethanol_pct=(current_ethanol_l+space*e_pump)/tank*100.0;
    } else if (x>=space) {
        r.outcome=FUEL_BLEND_ALL_E85; r.e85_liters=space; r.pump_liters=0;
        r.resulting_ethanol_pct=(current_ethanol_l+space*e_e85)/tank*100.0;
    } else {
        r.outcome=FUEL_BLEND_BOTH; r.e85_liters=x; r.pump_liters=space-x;
        r.resulting_ethanol_pct=in.target_ethanol_pct;
    }
    return r;
}

#endif
