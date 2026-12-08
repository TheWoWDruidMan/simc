// ==========================================================================
// Dedmonwakeen's Raid DPS/TPS Simulator.
// Send questions to natehieter@gmail.com
// ==========================================================================

#include "unique_gear.hpp"

#include "dbc/racial_spells.hpp"
#include "player/scaling_metric_data.hpp"
#include "player/pet_spawner.hpp"
#include "sc_enums.hpp"
#include "sim/expressions.hpp"
#include "unique_gear_dragonflight.hpp"
#include "unique_gear_shadowlands.hpp"
#include "unique_gear_thewarwithin.hpp"
#include "unique_gear_midnight.hpp"
#include "util/util.hpp"

#include <cctype>
#include <memory>
#include <regex>

#include "simulationcraft.hpp"

using namespace unique_gear;

#define maintenance_check( ilvl ) static_assert( (ilvl) >= 90, "unique item below min level, should be deprecated." )

namespace { // UNNAMED NAMESPACE

/**
 * Forward declarations so we can reorganize the file a bit more sanely.
 */

namespace enchants
{
  /* Legacy Enchants */
  void crusader( special_effect_t& );
  void executioner( special_effect_t& );
  void hurricane_spell( special_effect_t& );
  void meta_gem_effect( special_effect_t& );

  /* Mists of Pandaria */
  void dancing_steel( special_effect_t& );
  void jade_spirit( special_effect_t& );
  void windsong( special_effect_t& );
  void rivers_song( special_effect_t& );
  void colossus( special_effect_t& );

  /* Warlords of Draenor */
  void hemets_heartseeker( special_effect_t& );
  void mark_of_bleeding_hollow( special_effect_t& );
  void mark_of_the_thunderlord( special_effect_t& );
  void mark_of_the_shattered_hand( special_effect_t& );
  void mark_of_the_frostwolf( special_effect_t& );
  void mark_of_blackrock( special_effect_t& );
  void mark_of_warsong( special_effect_t& );
  void megawatt_filament( special_effect_t& );
  void oglethorpes_missile_splitter( special_effect_t& );
}

namespace profession
{
  void nitro_boosts( special_effect_t& );
  void grounded_plasma_shield( special_effect_t& );
  void zen_alchemist_stone( special_effect_t& );
  void draenor_philosophers_stone( special_effect_t& );
}

namespace item
{
  /* Misc */
  void chains_of_ice_runic_power( special_effect_t& );
  void heartpierce( special_effect_t& );
  void darkmoon_card_greatness( special_effect_t& );
  void vial_of_shadows( special_effect_t& );
  void deathbringers_will( special_effect_t& );
  void cunning_of_the_cruel( special_effect_t& );
  void felmouth_frenzy( special_effect_t& );
  void matrix_restabilizer( special_effect_t& );
  void blazefury_medallion( special_effect_t& );
  void molten_ironfoe( special_effect_t& );
  void chillpike( special_effect_t& );
  void deaths_verdict( special_effect_t& );
  void goblet_of_nightmarish_ichor( special_effect_t& );
  void ceaseless_swarmgland( special_effect_t& );
  void sepulchers_savior( special_effect_t& );
  void sepulchers_savior_use( special_effect_t& );
  void jackhammer( special_effect_t& );
  void heartrazor( special_effect_t& );
  void night_blade( special_effect_t& );
  void untamed_blade( special_effect_t& );
  void singing_crystal_axe( special_effect_t& );
  void destiny( special_effect_t& );
  void blackout_truncheon( special_effect_t& );
  void despair( special_effect_t& );
  void lobotomizer( special_effect_t& );
  void headmasters_charge( special_effect_t& );
  void world_breaker( special_effect_t& );
  void variable_pulse_lightning_capacitor( special_effect_t& );
  void eskhandars_right_claw( special_effect_t& );
  void bryntroll( special_effect_t& );
  void landslide_dh( special_effect_t&, double ppm );
  void thunderfury( special_effect_t& );
  void bonereavers_edge( special_effect_t& );
  void sulfuras( special_effect_t& );
  void love_struck( special_effect_t& );
  void tiny_abomination_in_a_jar( special_effect_t& );
  void shadowmourne( special_effect_t& );
  void phantom_blade( special_effect_t& );
  void vibroblade( special_effect_t& );
  void dazzling_longsword( special_effect_t& );
  void annihilator( special_effect_t& );
  void nibelung( special_effect_t& );
  void dislodged_foreign_object( special_effect_t& );
  void black_bruise( special_effect_t& );
  void stack_per_cast_use( special_effect_t& );
  void blessing_of_the_black_book( special_effect_t& );
  void dragonspine_trophy( special_effect_t& );
  void houndmasters_weapons( special_effect_t& );
  void souldrinker( special_effect_t& );
  void gurthalak( special_effect_t& );
  void dragonwrath( special_effect_t& );

  /* Mists of Pandaria 5.2 */
  void rune_of_reorigination( special_effect_t& );
  void spark_of_zandalar( special_effect_t& );
  void unerring_vision_of_leishen( special_effect_t& );

  /* Mists of Pandaria 5.4 */
  void amplification( special_effect_t& );
  void black_blood_of_yshaarj( special_effect_t& );
  void cleave( special_effect_t& );
  void essence_of_yulon( special_effect_t& );
  void flurry_of_xuen( special_effect_t& );
  void prismatic_prison_of_pride( special_effect_t& );
  void purified_bindings_of_immerseus( special_effect_t& );
  void readiness( special_effect_t& );
  void skeers_bloodsoaked_talisman( special_effect_t& );
  void thoks_tail_tip( special_effect_t& );

  /* Warlords of Draenor 6.0 */
  void autorepairing_autoclave( special_effect_t& );
  void battering_talisman_trigger( special_effect_t& );
  void blackiron_micro_crucible( special_effect_t& );
  void forgemasters_insignia( special_effect_t& );
  void humming_blackiron_trigger( special_effect_t& );
  void spellbound_runic_band( special_effect_t& );
  void spellbound_solium_band( special_effect_t& );

  /* Warlords of Draenor 6.2 */
  void discordant_chorus( special_effect_t& );
  void empty_drinking_horn( special_effect_t& );
  void insatiable_hunger( special_effect_t& );
  void mirror_of_the_blademaster( special_effect_t& );
  void prophecy_of_fear( special_effect_t& );
  void soul_capacitor( special_effect_t& );
  void tyrants_decree( special_effect_t& );
  void unblinking_gaze_of_sethe( special_effect_t& );
  void warlords_unseeing_eye( special_effect_t& );
  void gronntooth_war_horn( special_effect_t& );
  void orb_of_voidsight( special_effect_t& );
  void infallible_tracking_charm( special_effect_t& );
  void witherbarks_branch( special_effect_t& );

  /* Timewalking Trinkets */
  void necromantic_focus( special_effect_t& );
  void sorrowsong( special_effect_t& );
}

namespace set_bonus
{
  // Generic passive stat aura adder for set bonuses
  void passive_stat_aura( special_effect_t& );
}

namespace racial
{
  void touch_of_the_grave( special_effect_t& );
  void entropic_embrace( special_effect_t& );
  void brush_it_off( special_effect_t& );
  void zandalari_loa( special_effect_t& );
  void combat_analysis( special_effect_t& );
}

namespace generic
{
  void skyfury( special_effect_t& );
  void enable_all_item_effects( special_effect_t& );
}

/*
 * CHANCE ON HIT, ROLLED ON EVERY LANDED MELEE HIT - which is what this file has
 * claimed since 10 September, and what the engine was not doing.
 *
 * `effect.weapon_proc = true` reads as "this weapon's proc". What it does inside
 * dbc_proc_callback_t is stricter than that:
 *
 *     weapon = effect.item->weapon();
 *     ...
 *     if ( !state->action->weapon || state->action->weapon != weapon ) return;
 *
 * A melee ABILITY carries no `action->weapon` in this build, so the first clause
 * threw every one of them away. Traced on a level 30 Arms warrior wearing
 * Shadowmourne: 139 auto attacks and 210 ability casts (slam 66, overpower 64,
 * mortal strike 57, execute 23), and EVERY proc driver on the character rolled
 * exactly 139 times, all of them on auto_attack_mh. Not one ability rolled
 * anything, for eight days, while the comment above chance_on_hit_from_ppm
 * explained at length why they should.
 *
 * WHAT THE LOGS SAY, and they are not ambiguous. From the author's own combat logs
 * (audits/2026-09-18-what-rolls-a-chance-on-hit.py), counting procs with NO auto
 * attack in the 60ms before them - which an auto attack cannot have caused:
 *
 *     Bonereaver's Edge      94 ability-only procs   against  65 auto-only
 *     Shadowmourne          480 ability-only procs   against 482 auto-only
 *
 * And the plainest evidence of all: Shadowmourne produced 1,224 procs against
 * 1,213 white swings on one character. More procs than auto attacks is not
 * something one roll per auto attack can ever produce.
 *
 * THE HAND RULE IS KEPT; ONLY THE ABILITY CLAUSE IS RELAXED. An auto attack
 * still rolls only for the hand that swung it, so a proc in the off hand cannot
 * fire off a main-hand swing. An ability has no hand, is one attack, and rolls
 * once. That is the game's behaviour, and it is the whole of the difference.
 */
/*
 * WHAT COUNTS AS A MELEE HIT for these procs (8 October 2026, the author's dummy logs; Tiny Abomination in a Jar is the
 * counter - it procs on 100% of qualifying hits - with Shadowmourne, Crusader and Bonereaver's Edge beside it):
 *
 *   - A hit that DEALS damage. A DoT a poison refreshes, or a cast whose damage is its child strikes, is not one.
 *     Assassination: 43 Deadly Poison hits + 76 other melee hits = 119, against 121 motes - while the engine was also
 *     counting ~270 Deadly Poison refreshes.
 *   - Melee spells (the game's damage class), poison hits included, AND magic spells that start auto-attack
 *     (attribute 41): Blood Boil 0.52 and Death's Caress 0.72 Soul Fragments per isolated hit. Magic spells without it
 *     never: Eye Beam 0 of 1,180 hits, Immolation Aura 0/719, Consecration 0/2,051, Avenger's Shield 0/196.
 *   - WEAPON procs (Crusader, Bonereaver's, the armor-shred weapons) not from SHIELD attacks: Shield Slam 0 of 1,002
 *     hits and Shield of the Righteous 0 of 28, on characters whose Thunder Clap and Revenge did proc them. The spell
 *     data marks both "Requires armor: Shield". Aura procs (Shadowmourne, the jar) are not limited this way.
 */
static bool lands_as_melee_hit( const action_state_t* s, bool weapon_proc )
{
  if ( !s || !s->action )
    return false;
  /*
   * ONE EXCEPTION to "deals damage": a warrior's bleed landing - Rend (388539) or Deep Wounds (262115 / 115767) - is a
   * hit of its own for the AURA procs. the author's raid logs on WarcraftLogs (Protection, jar worn, isolated hits):
   * Thunder Clap 227 motes from 109 hits (it puts Rend on almost every time), Devastate 177/90, Revenge 142/71,
   * Execute 22/11 (Deep Wounds) - two each - against Shield Slam 144/144 and white swings 142/142, which apply neither.
   * His Fury dummy log shows the same: a Rend refresh landing with a swing gave a second mote. Weapon procs do not take
   * it: Crusader on the same Protection characters read 0.049 a hit, where counting the bleeds would make it ~0.064.
   * Poison and disease DoTs do not count either (Deadly Poison refreshes, Blood Boil's Blood Plague - one mote each).
   */
  if ( s->result_amount <= 0 )
  {
    const unsigned id = s->action->data().id();
    if ( weapon_proc || !( id == 388539 || id == 262115 || id == 115767 ) )
      return false;
  }
  const spell_data_t& d = s->action->data();
  if ( s->proc_type() == PROC1_MAGIC_SPELL && !d.flags( static_cast<spell_attribute>( 41u ) ) )
    return false;
  // Flame Shock (188389) carries attribute 41 but is NOT a hit for these procs (11 Oct 2026, the author's level 30
  // Enhancement dummy log, jar worn): 0 motes from the 3 casts with no other hit near them, 0 from 22 ticks.
  // Howling Blast (same attribute, Frost DK, same log) does count: 4 motes from 4 isolated casts.
  if ( d.id() == 188389 )
    return false;
  if ( weapon_proc && d.equipped_class() == ITEM_CLASS_ARMOR )
    return false;
  return true;
}

/*
 * The warrior bleeds that count for aura procs (lands_as_melee_hit) do no damage when they land, so they never reach an
 * impact proc - they only "land". This listens for exactly those landings and hands them to the aura proc's own
 * callback, which then rolls as for any other hit. Nothing else comes through here, so no hit is counted twice.
 */
struct bleed_landing_cb_t final : public dbc_proc_callback_t
{
  dbc_proc_callback_t* main;

  bleed_landing_cb_t( const special_effect_t& e, dbc_proc_callback_t* m ) : dbc_proc_callback_t( e.player, e ), main( m )
  {
  }

  void trigger( const proc_data_t& d, player_t* t, action_state_t* s, proc_trigger_type_e type ) override
  {
    if ( !s || !s->action || s->result_amount > 0 )
      return;
    const unsigned id = s->action->data().id();
    if ( id != 388539 && id != 262115 && id != 115767 )
      return;
    main->trigger( d, t, s, type );
  }
};

// The landing listener needs an effect of its own (a callback keeps a reference to it for life): same driver, "landed"
// instead of "hit". Built once per aura proc and kept for the run.
static void listen_for_bleed_landings( const special_effect_t& effect, dbc_proc_callback_t* main )
{
  auto* e = new special_effect_t( effect );
  e->proc_flags_  = PF_MELEE_ABILITY;
  e->proc_flags2_ = PF2_LANDED;
  new bleed_landing_cb_t( *e, main );
}

struct chance_on_hit_cb_t : public dbc_proc_callback_t
{
  const weapon_t* hand;
  bool weapon_rule = true;  // shield attacks excluded; Shadowmourne (an aura) clears it
  bool demon_blades = false;  // Landslide on a Demon Hunter: Demon Blades rolls it too (item::landslide_dh)
  bool melee_range_only = false;  // Crusader: never from the ranged attacks below
  // 14 Nov 2026 (the author: "be careful extending this beyond chance on hit effects because things like souldrinker work
  // differently"): false for equip-aura procs (item effect trigger 1 - Souldrinker, No'Kaled), which the 14 Nov rules below
  // (off-hand items vs no-weapon hits, Main Gauche, Fury off-hand abilities, Keg Smash / Immolation Aura) were not measured on.
  bool chance_on_hit_item = true;
  // Cat form (27 Nov 2026, see trigger): found once.
  buff_t* cat_form     = nullptr;
  bool cat_form_looked = false;

  chance_on_hit_cb_t( const special_effect_t& effect )
    : dbc_proc_callback_t( effect.item, effect ),
      hand( effect.item ? effect.item->weapon() : nullptr )
  {
  }

  void trigger( const proc_data_t& data, player_t* target, action_state_t* state,
                proc_trigger_type_e type ) override
  {
    /*
     * CRUSADER IS NEVER ROLLED BY A RANGED ATTACK (13 Oct 2026). the author's WarcraftLogs raids, Midnight, hits with no other
     * hit within 40 ms: Judgment 0 procs from 416 (Retribution/Holy 20271) and 0 from 484 (Protection 275779), Hammer of
     * Wrath 0 from 331 (24275 / 1279408), Avenger's Shield 0 from 525, Heroic Throw 0 from 42 - all 30-yard attacks - where
     * Final Verdict, Divine Storm, Blessed Hammer, Crusader Strike and Blade of Justice roll it at ~5% a hit. Dragonspine
     * Trophy does proc from Judgment (6/101) and Hammer of Wrath (4/43): its trigger takes ranged hits, so this is
     * Crusader's alone.
     */
    if ( melee_range_only && state && state->action )
    {
      switch ( state->action->data().id() )
      {
        case 20271: case 275779: case 24275: case 1279408: case 31935: case 57755:
          return;
        default:
          break;
      }
    }

    if ( !lands_as_melee_hit( state, weapon_rule ) )
      return;

    /*
     * FURY: AN OFF-HAND ABILITY HIT ALSO ROLLS THE MAIN-HAND ITEM (14 Nov 2026, the author: "I'm 100% sure things like whirlwind
     * proc it even in offhand"). the author's Fury raids, gear per fight: a main-hand Untamed Blade procs from Rampage's off-hand
     * hit (184707, which also procs an off-hand Singing Crystal Axe 21/483) at its full rate, 69 / 1,189 lone hits = 5.8%,
     * and from off-hand Whirlwind hits whose main-hand hit was parried, 4 / 118 (lone parries never proc: 0 / 121). Total
     * fit, every fight: main-hand Untamed 2,792 procs = 8.3% over main-hand hits + Rampage alone, 5.5% with the off-hand
     * Whirlwind / Raging Blow / Execute hits (lone-hit rate 5.7-6.2%), 4.9% if off-hand auto attacks counted too - so they
     * do not; Destiny the same (7.7 / 4.8 / 4.4%). The other way never: main-hand hits -> off-hand Singing Axe 3 / 949
     * Bloodthirsts, 0 / 23 lone main-hand Whirlwinds. Weapon items only.
     */
    const bool fury_offhand_ability = chance_on_hit_item && effect.source == SPECIAL_EFFECT_SOURCE_ITEM && state && state->action &&
                                      state->action->special && listener->type == WARRIOR &&
                                      listener->specialization() == WARRIOR_FURY && hand == &( listener->main_hand_weapon ) &&
                                      state->action->weapon == &( listener->off_hand_weapon );
    if ( state && state->action && state->action->weapon && hand &&
         state->action->weapon != hand && !fury_offhand_ability )
    {
      return;
    }

    /*
     * ...BUT NOT EVERY OFF-HAND WHIRLWIND HIT (14 Nov 2026, the author's Fury logs, all 248 wearer rows, main-hand item fights,
     * lone hits, expected = each item's own lone Bloodthirst + main-hand Rampage rate in the same fights; Shadowmourne left
     * out, it is an equip aura): the FIRST off-hand Whirlwind hit (44949) rolls the main-hand item at its full rate, 8 / 101
     * (expected 7.9), and so does Rampage's off-hand hit, 284 / 3,978 (340); the LATER off-hand hits (199851, the
     * "whirlwind_oh_others" here) only 5 / 200 against 15.7 expected - 0.32 of the rate (Untamed 2/98, Bonereaver 3/84,
     * Destiny 0/17). A 30 Fury single-target sim lands ~154 of those a fight, so it is not a rounding error.
     */
    if ( fury_offhand_ability && state->action->data().id() == 199851 && !listener->rng().roll( 0.32 ) )
      return;

    // Keg Smash and Immolation Aura roll no weapon item: Brewmaster main-hand Right Claw 0 / 329 lone Keg Smashes (Windwalker
    // 0 / 23) against Tiger Palm 4.0%, Rushing Jade Wind 5.7%; Vengeance Immolation Aura 0 / 112 (initial) and 5 / 672.
    // Souldrinker (an equip aura) is the other way round on Keg Smash (14 Nov 2026, the author's Brewmaster logs, two Souldrinkers,
    // each copy's own Drain Life spell): Keg Smash procs BOTH, 33 + 34 of 251 lone hits (15% each), as Spinning Crane Kick
    // (537 + 525 of 3,522) and Blackout Kick do; Tiger Palm only the main-hand copy (29 / 190, off-hand copy 0). Immolation
    // Aura procs it no more than the weapons: 1 / 332 lone hits (Vengeance, main-hand Souldrinker), ~50 expected.
    if ( effect.source == SPECIAL_EFFECT_SOURCE_ITEM && hand && state && state->action )
    {
      switch ( state->action->data().id() )
      {
        case 121253:
          if ( chance_on_hit_item )
            return;
          break;
        case 258920: case 258921: case 258922:
          return;
        default:
          break;
      }
    }

    /*
     * A HIT WITH NO WEAPON IS A MAIN-HAND ROLL; MAIN GAUCHE ROLLS NO ITEM (14 Nov 2026, the author: "be SURE proven"). Outlaw
     * raids with Eskhandar's Right Claw, gear read per fight: Claw OFF hand (27 fights) - 126 procs / 2,772 off-hand swings
     * (split by size) = 4.55%, its own 4.33% a roll, so nothing else rolls it: Pistol Shot 0 of 87 lone hits, and Main
     * Gauche's 1,310 hits or the off hand's Instant Poisons would add ~57 / ~60. Claw MAIN hand (56 fights): 573 procs
     * = 4.44% only over main-hand swings + abilities + every Instant Poison + Blade Flurry (13,709 rolls); without the
     * poisons it would be 8.4%, against ~3.4% on lone hits (Pistol Shot 9 of 189). The sim rolled the off-hand Claw on
     * Pistol Shot, Between the Eyes and Main Gauche: 21 procs a fight, 6.2% of its off-hand swings (game 4.55%).
     */
    if ( chance_on_hit_item && effect.source == SPECIAL_EFFECT_SOURCE_ITEM && state && state->action && hand &&
         hand == &( listener->off_hand_weapon ) && !state->action->weapon )
      return;
    if ( chance_on_hit_item && effect.source == SPECIAL_EFFECT_SOURCE_ITEM && hand && state && state->action && state->action->data().id() == 86392 )
      return;

    /*
     * 12 Oct 2026, a level 30 Havoc dummy log (player report via the author; WarcraftLogs bBn9cJd2f6PjDmvg, 299.8 s, Eskhandar's
     * Right Claw + Dragonspine Trophy): Blade Dance, Death Sweep and Felblade hits proc these items in game - procs with no
     * other hit within 30 ms of them, e.g. Dragonspine 3 times on a lone Felblade. The engine runs those hits as background
     * child actions, which it files as procs, and a chance-on-hit item cannot proc from a proc: only auto attacks, Chaos
     * Strike and Annihilation rolled (243 rolls a fight for Right Claw against ~700 landed weapon hits). A Demon Hunter
     * hit from its own ability that starts auto-attack (attribute 41) rolls as the ability it is. Demon Blades lacks the
     * attribute and stays out: it lands on every landed swing, and with it counted Right Claw would read 3.1% a roll
     * against its own 4.33%; without it the log reads 4.35%.
     */
    if ( type == proc_trigger_type_e::TRIGGER_ACTION_PROC && state && state->action && listener->type == DEMON_HUNTER &&
         state->action->player == listener && state->action->data().class_family() == 107 &&
         ( state->action->data().flags( static_cast<spell_attribute>( 41u ) ) ||
           ( demon_blades && state->action->data().id() == 203796 ) ) )
      type = proc_trigger_type_e::TRIGGER_ACTION;

    /*
     * CAT FORM (27 Nov 2026, the author: a level 30 Feral Best in Slot picked Eskhandar's Right Claw over every two-hander - "fix
     * it all, proven no assumptions"). the author's WarcraftLogs uploads, 5 Feral players wearing Dragonspine Trophy (1 PPM,
     * 20 s cooldown) with a 3.6 s two-hander (Distant Land / Bloodfall), gear read per fight, hits with no other hit within
     * 40 ms and outside the cooldown: cat auto attacks 60 procs / 3,450 = 1.74% (+-0.44) - the cat's own 1.0 s swing
     * (1.67%), not the weapon's 3.6 s (6.0%); Shred 52 / 814 = 6.4%, Rake, Ferocious Bite and Thrash with it 88 / 1,367 =
     * 6.4% - the WEAPON's 3.6 s (6.0%), not 1.0 s (1.67%). The engine rolled both at the cat weapon's 1.0 s for a PPM item
     * (Dragonspine: Shred 1.67% against the game's 6.4%) and at the weapon's own speed for a weapon item with a fixed chance
     * per hit (Eskhandar's Right Claw: 4.33% on every cat auto attack against 1.67%). In cat form an old chance-on-hit
     * effect now rolls a PPM rate at 1.0 s on an auto attack and at the equipped weapon's own speed on an ability; a weapon
     * item or enchant whose chance is set from its weapon's speed rolls that chance on an ability and that chance x 1.0 /
     * speed on an auto attack. Bear form is not measured and is unchanged.
     * WEAPON ITEMS CORRECTED (6 Dec 2026, a player's level 30 Feral log via the author, WarcraftLogs mLRkpJD6jzPQcBKy, 300 s
     * dummy, The Jackhammer known by its proc 13533): the rule above was MEASURED on a trinket (Dragonspine) and applied to
     * weapon items by analogy. The Jackhammer procs 4 / 385 cat auto attacks and 3 / 174 Shred, Rake and Ferocious Bite
     * hits - the paw's 1.0 s (1.67%) on every hit, not its own 3.6 s (6.0%) on abilities (10.4 expected, p ~0.006); game
     * uptime 20.4% where this rolled 50.0%. Same fight, Dragonspine still procs from abilities at the weapon's speed. So a
     * weapon ITEM's own effect (source item, on a weapon) now rolls every cat hit as a 1.0 s swing; trinkets keep the rule
     * above; weapon enchants (Crusader, Landslide) are not measured in Cat Form and keep it too.
     */
    if ( chance_on_hit_item && listener->type == DRUID && state && state->action && !rppm )
    {
      if ( !cat_form_looked )
      {
        cat_form        = buff_t::find( listener, "cat_form" );
        cat_form_looked = true;
      }
      const item_t& mh   = listener->items[ SLOT_MAIN_HAND ];
      const double speed = mh.parsed.data.delay > 0 ? mh.parsed.data.delay / 1000.0 : 0.0;
      if ( cat_form && cat_form->check() && speed > 0 && ( ppm > 0 || ( hand && proc_chance > 0 ) ) )
      {
        // A weapon item's own effect rolls every cat hit at the paw's 1.0 s (6 Dec 2026, above).
        const bool weapon_item  = hand && effect.source == SPECIAL_EFFECT_SOURCE_ITEM;
        const bool swing        = weapon_item || state->action == listener->main_hand_attack;
        const double old_chance = proc_chance;
        const double old_ppm    = ppm;
        if ( ppm > 0 )
          proc_chance = ppm * ( swing ? 1.0 : speed ) / 60.0;
        else if ( swing )
          proc_chance = proc_chance * 1.0 / speed;
        ppm = 0;
        dbc_proc_callback_t::trigger( data, target, state, type );
        proc_chance = old_chance;
        ppm         = old_ppm;
        return;
      }
    }

    dbc_proc_callback_t::trigger( data, target, state, type );
  }
};

/*
 * Build the callback for a legacy chance-on-hit weapon or enchant.
 *
 * `weapon_proc` is forced FALSE here on purpose: the hand check now lives in
 * chance_on_hit_cb_t above, and leaving the flag set would re-apply the strict
 * gate and throw every ability away again.
 */
static dbc_proc_callback_t* chance_on_hit( special_effect_t& effect )
{
  effect.weapon_proc = false;
  effect.proc_flags_ |= PF_MAGIC_SPELL;  // the magic spells that start auto-attack - see lands_as_melee_hit
  return new chance_on_hit_cb_t( effect );
}

/**
 * Select attribute operator for buffs. Selects the attribute based on the
 * comparator given (std::greater for example), based on all defined attributes
 * that the stat buff is using. Note that this is for _ATTRIBUTES_ only. Using
 * it for any kind of stats will not work (for now).
 *
 * TODO: Generic way to get "composite" stat_e, so we can extend this class to
 * work on all Blizzard stats.
 */
template<template<typename> class CMP>
struct select_attr
{
  CMP<double> comparator;

  bool operator()( const stat_buff_t& buff ) const
  {
    // Comparing to 0 isn't exactly "correct", however the odds of an actor
    // having zero for all primary attributes is slim to none. If for some
    // reason all checked attributes are 0, the last checked attribute will be
    // the one selected. The order of stats checked is determined by the
    // stat_buff_creator add_stats() calls.
    double compare_to = 0;
    stat_e compare_stat = STAT_NONE;
    stat_e my_stat = STAT_NONE;

    for ( size_t i = 0, end = buff.stats.size(); i < end; i++ )
    {
      if ( this == buff.stats[ i ].check_func.target<select_attr<CMP> >() )
        my_stat = buff.stats[ i ].stat;

      attribute_e stat = static_cast<attribute_e>( buff.stats[ i ].stat );
      double val = buff.player -> get_attribute( stat );
      if ( ! compare_to || comparator( val, compare_to ) )
      {
        compare_to = val;
        compare_stat = buff.stats[ i ].stat;
      }
    }

    return compare_stat == my_stat;
  }
};

std::string suffix( const item_t* item )
{
  assert( item );
  if ( item -> slot == SLOT_OFF_HAND )
    return "_oh";
  return "";
}

std::string tokenized_name( const spell_data_t* data )
{
  return util::tokenize_fn( data -> name_cstr() );
}

// Enchants ================================================================

void enchants::mark_of_bleeding_hollow( special_effect_t& effect )
{
  // Custom callback to help the special effect initialization, we can use
  // generic initialization for the enchant, but the game client data does not
  // link driver to the procced spell, so we do it here.

  effect.type = SPECIAL_EFFECT_EQUIP;
  effect.trigger_spell_id = 173322;

  new dbc_proc_callback_t( effect.item, effect );
}

void enchants::megawatt_filament( special_effect_t& effect )
{
  // Custom callback to help the special effect initialization, we can use
  // generic initialization for the enchant, but the game client data does not
  // link driver to the procced spell, so we do it here.

  effect.type = SPECIAL_EFFECT_EQUIP;
  effect.trigger_spell_id = 156060;

  new dbc_proc_callback_t( effect.item, effect );
}

void enchants::oglethorpes_missile_splitter( special_effect_t& effect )
{
  // Custom callback to help the special effect initialization, we can use
  // generic initialization for the enchant, but the game client data does not
  // link driver to the procced spell, so we do it here.

  effect.type = SPECIAL_EFFECT_EQUIP;
  effect.trigger_spell_id = 156055;

  new dbc_proc_callback_t( effect.item, effect );
}

void enchants::hemets_heartseeker( special_effect_t& effect )
{
  // Custom callback to help the special effect initialization, we can use
  // generic initialization for the enchant, but the game client data does not
  // link driver to the procced spell, so we do it here.

  effect.type = SPECIAL_EFFECT_EQUIP;
  effect.trigger_spell_id = 173288;

  new dbc_proc_callback_t( effect.item, effect );
}

void enchants::mark_of_blackrock( special_effect_t& effect )
{
  effect.type = SPECIAL_EFFECT_EQUIP;

  struct mob_proc_callback_t : public dbc_proc_callback_t
  {
    mob_proc_callback_t( const item_t* i, const special_effect_t& effect ) :
      dbc_proc_callback_t( i, effect )
    { }

    void trigger( const proc_data_t& data, player_t* t, action_state_t* s, proc_trigger_type_e type ) override
    {
      if ( listener -> resources.pct( RESOURCE_HEALTH ) >= 0.6 )
        return;

      dbc_proc_callback_t::trigger( data, t, s, type );
    }
  };

  new mob_proc_callback_t( effect.item, effect );
}

void enchants::mark_of_warsong( special_effect_t& effect )
{
  // Custom callback to help the special effect initialization, we can use
  // generic initialization for the enchant, but the game client data does not
  // link driver to the procced spell, so we do it here.

  effect.type = SPECIAL_EFFECT_EQUIP;
  effect.trigger_spell_id = 159675;
  effect.reverse = true;

  new dbc_proc_callback_t( effect.item, effect );
}

void enchants::mark_of_the_thunderlord( special_effect_t& effect )
{
  struct mott_buff_t : public stat_buff_t
  {
    unsigned extensions;
    unsigned max_extensions;

    mott_buff_t( const item_t* item, const std::string& name, unsigned max_ext ) :
      stat_buff_t( item -> player, name, item -> player -> find_spell( 159234 ) ),
      extensions( 0 ), max_extensions( max_ext )
    { }

    void extend_duration( timespan_t extend_duration ) override
    {
      if ( extensions < max_extensions )
      {
        stat_buff_t::extend_duration( extend_duration );
        extensions++;
      }
    }

    void execute( int stacks, double value, timespan_t duration ) override
    { stat_buff_t::execute( stacks, value, duration ); extensions = 0; }

    void reset() override
    { stat_buff_t::reset(); extensions = 0; }

    void expire_override( int expiration_stacks, timespan_t remaining_duration ) override
    { stat_buff_t::expire_override( expiration_stacks, remaining_duration ); extensions = 0; }
  };

  buff_t* b = buff_t::find( effect.player, effect.name() );
  if ( ! b )
  {
    b = new mott_buff_t( effect.item, effect.name(), 3 );
  }

  // Max extensions is hardcoded, no spell data to fetch it
  effect.custom_buff = b;

  // Setup another proc callback, that uses the same driver as the proc that
  // triggers the buff, however it only procs on crits. This callback will
  // extend the duration of the buff, only if the buff is up. The extension
  // capping is handled in the buff itself.
  special_effect_t* effect2 = new special_effect_t( effect.item );
  effect2 -> name_str = effect.name() + "_crit_driver";
  effect2 -> proc_chance_ = 1;
  effect2 -> ppm_ = 0;
  effect2 -> spell_id = effect.spell_id;
  effect2 -> custom_buff = effect.custom_buff;
  effect2 -> cooldown_ = timespan_t::zero();
  effect2 -> proc_flags2_ = PF2_CRIT;

  // Inject the crit driver into the item special effects, so it is conceptually in the "right
  // place". Rather ugly, but this works, better would probably be just to make
  // special_effect_t::item pointer not const, but that is a more extensive change.
  item_t& item = const_cast<item_t&>( *effect.item );
  item.parsed.special_effects.push_back( effect2 );

  struct mott_crit_callback_t : public dbc_proc_callback_t
  {
    mott_crit_callback_t( const item_t* item, const special_effect_t& effect ) :
      dbc_proc_callback_t( item, effect )
    { }

    void trigger( const proc_data_t& data, player_t* t, action_state_t* s, proc_trigger_type_e type ) override
    {
      if ( proc_buff -> check() )
      {
        dbc_proc_callback_t::trigger( data, t, s, type );
      }
    }

    void execute( const spell_data_t*, player_t*, action_state_t* ) override
    {
      if ( proc_buff -> check() )
        proc_buff -> extend_duration( timespan_t::from_seconds( 2 ) );
    }
  };

  new dbc_proc_callback_t( effect.item, effect );
  new mott_crit_callback_t( effect.item, *effect.item -> parsed.special_effects.back() );
}

void enchants::mark_of_the_frostwolf( special_effect_t& effect )
{
  effect.type = SPECIAL_EFFECT_EQUIP;

  stat_buff_t* buff = static_cast<stat_buff_t*>( buff_t::find( effect.player, "mark_of_the_frostwolf" ) );
  if ( ! buff )
  {
    buff = make_buff<stat_buff_t>( effect.player, "mark_of_the_frostwolf", effect.player -> find_spell( 159676 ) );
  }
  effect.custom_buff = buff;

  new dbc_proc_callback_t( effect.item, effect );
}

void enchants::mark_of_the_shattered_hand( special_effect_t& effect )
{
  effect.trigger_spell_id = 159238;
  effect.name_str = effect.item -> player -> find_spell( 159238 ) -> name_cstr();

  struct bleed_attack_t : public attack_t
  {
    bleed_attack_t( player_t* p, const special_effect_t& effect ) :
      attack_t( effect.name(), p, p -> find_spell( effect.trigger_spell_id ) )
    {
      hasted_ticks = false;
      background = true;
      callbacks = false;
      special = true;
      may_miss = may_block = may_dodge = may_parry = false;
      may_crit = true;
      tick_may_crit = false;
      ignores_armor = true;
    }
  };

  action_t* bleed = effect.player -> find_action( "shattered_bleed" );
  if ( ! bleed )
  {
    bleed = effect.item -> player -> create_proc_action( "shattered_bleed", effect );
  }

  if ( ! bleed )
  {
    bleed = new bleed_attack_t( effect.item -> player, effect );
  }

  effect.execute_action = bleed;
  effect.proc_flags_ = PF_ALL_DAMAGE; // DBC says procs off heals, but that's nothing but trouble.

  new dbc_proc_callback_t( effect.item, effect );
}

void enchants::colossus( special_effect_t& effect )
{
  const spell_data_t* spell = effect.item -> player-> find_spell( 116631 );

  auto buff = make_buff<absorb_buff_t>( effect.item -> player,
                             tokenized_name( spell ) + suffix( effect.item ),
                             spell );
  buff->set_absorb_source( effect.item -> player -> get_stats( tokenized_name( spell ) + suffix( effect.item ) ) )
      ->set_activated( false );

  effect.custom_buff = buff;

  new dbc_proc_callback_t( effect.item, effect );
}

void enchants::rivers_song( special_effect_t& effect )
{
  const spell_data_t* spell = effect.item -> player -> find_spell( 116660 );

  stat_buff_t* buff = static_cast<stat_buff_t*>( buff_t::find( effect.item -> player, tokenized_name( spell ) ) );

  if ( ! buff )
  {
    buff = make_buff<stat_buff_t>( effect.item -> player, tokenized_name( spell ), spell );
    buff->set_activated( false );
  }

  effect.custom_buff = buff;

  new dbc_proc_callback_t( effect.item, effect );
}

void enchants::dancing_steel( special_effect_t& effect )
{
  // Account for Bloody Dancing Steel and Dancing Steel buffs
  const spell_data_t* spell = effect.item -> player -> find_spell( effect.spell_id == 142531 ? 142530 : 120032 );

  double value = spell -> effectN( 1 ).average( effect.item -> player );

  stat_buff_t* buff = static_cast<stat_buff_t*>( buff_t::find( effect.item -> player, effect.name() ) );
  if ( ! buff )
  {
    buff = make_buff<stat_buff_t>( effect.item -> player, effect.name(), spell );
    buff->add_stat( STAT_STRENGTH, value, select_attr<std::greater>() )
        ->add_stat( STAT_AGILITY,  value, select_attr<std::greater>() )
        ->set_activated( false );
  }

  effect.custom_buff = buff;

  new dbc_proc_callback_t( effect.item, effect );
}

struct jade_spirit_check_func
{
  bool operator()( const stat_buff_t& buff )
  {
    if ( buff.player -> resources.max[ RESOURCE_MANA ] <= 0.0 )
      return false;

    return buff.player -> resources.pct( RESOURCE_MANA ) < 0.25;
  }
};

void enchants::jade_spirit( special_effect_t& effect )
{
  const spell_data_t* spell = effect.item -> player -> find_spell( 104993 );

  double int_value = spell -> effectN( 1 ).average( effect.item -> player );
  double spi_value = spell -> effectN( 2 ).average( effect.item -> player );

  // Set trigger spell here, so special_effect_t::name() returns a pretty name
  // for the custom buff.
  effect.trigger_spell_id = 104993;

  stat_buff_t* buff = static_cast<stat_buff_t*>( buff_t::find( effect.item -> player, effect.name() ) );
  if ( ! buff )
  {
    buff = make_buff<stat_buff_t>( effect.item -> player, effect.name(), spell );
    buff->add_stat( STAT_INTELLECT, int_value )
        ->add_stat( STAT_SPIRIT, spi_value, jade_spirit_check_func() )
        ->set_activated( false );
  }

  effect.custom_buff = buff;

  new dbc_proc_callback_t( effect.item -> player, effect );
}

struct windsong_callback_t : public dbc_proc_callback_t
{
  stat_buff_t* haste, *crit, *mastery;

  windsong_callback_t( const item_t* i,
                       const special_effect_t& effect,
                       stat_buff_t* hb,
                       stat_buff_t* cb,
                       stat_buff_t* mb ) :
                 dbc_proc_callback_t( i, effect ),
    haste( hb ), crit( cb ), mastery( mb )
  { }

  void execute( const spell_data_t*, player_t*, action_state_t* ) override
  {
    stat_buff_t* buff;

    int p_type = ( int ) ( listener -> sim -> rng().real() * 3.0 );
    switch ( p_type )
    {
      case 0: buff = haste; break;
      case 1: buff = crit; break;
      case 2:
      default:
        buff = mastery; break;
    }

    buff -> trigger();
  }
};

void enchants::windsong( special_effect_t& effect )
{
  const spell_data_t* mastery = effect.item -> player -> find_spell( 104510 );
  const spell_data_t* haste = effect.item -> player -> find_spell( 104423 );
  const spell_data_t* crit = effect.item -> player -> find_spell( 104509 );

  stat_buff_t* mastery_buff = make_buff<stat_buff_t>( effect.item -> player, "windsong_mastery" + suffix( effect.item ), mastery );
  mastery_buff->set_activated( false );
  stat_buff_t* haste_buff   = make_buff<stat_buff_t>( effect.item -> player, "windsong_haste" + suffix( effect.item ), haste );
  haste_buff->set_activated( false );
  stat_buff_t* crit_buff    = make_buff<stat_buff_t>( effect.item -> player, "windsong_crit" + suffix( effect.item ), crit );
  crit_buff->set_activated( false );

  //effect.name_str = tokenized_name( mastery ) + suffix( item );

  new windsong_callback_t( effect.item, effect, haste_buff, crit_buff, mastery_buff );
}

struct hurricane_spell_proc_t : public dbc_proc_callback_t
{
  buff_t *mh_buff, *oh_buff, *s_buff;

  hurricane_spell_proc_t( const special_effect_t& effect, buff_t* mhb, buff_t* ohb, buff_t* sb ) :
    dbc_proc_callback_t( effect.item -> player, effect ),
    mh_buff( mhb ), oh_buff( ohb ), s_buff( sb )
  { }

  void execute( const spell_data_t*, player_t*, action_state_t* ) override
  {
    if ( mh_buff && mh_buff -> check() )
      mh_buff -> trigger();
    else if ( oh_buff && oh_buff -> check() )
      oh_buff -> trigger();
    else
      s_buff -> trigger();
  }
};

void enchants::hurricane_spell( special_effect_t& effect )
{
  int n_hurricane_enchants = 0;

  if ( effect.item -> player -> items[ SLOT_MAIN_HAND ].parsed.enchant_id == 4083 ||
       util::str_compare_ci( effect.item -> player -> items[ SLOT_MAIN_HAND ].option_enchant_str, "hurricane" ) )
    n_hurricane_enchants++;

  if ( effect.item -> player -> items[ SLOT_OFF_HAND ].parsed.enchant_id == 4083 ||
       util::str_compare_ci( effect.item -> player -> items[ SLOT_OFF_HAND ].option_enchant_str, "hurricane" ) )
    n_hurricane_enchants++;

  buff_t* mh_buff = buff_t::find( effect.item -> player, "hurricane" );
  buff_t* oh_buff = buff_t::find( effect.item -> player, "hurricane_oh" );

  // If we have 2 hurricane enchants, and we're creating the first one
  // (opposite hand weapon buff has not been created), bail out early.  Note
  // that this presumes that the spell item enchant has the procs spell ids in
  // correct order (which they are, at the moment).
  if ( n_hurricane_enchants == 2 && ( ! mh_buff || ! oh_buff ) )
    return;

  const spell_data_t* driver = effect.item -> player -> find_spell( effect.spell_id );
  const spell_data_t* spell = driver -> effectN( 1 ).trigger();
  stat_buff_t* spell_buff = make_buff<stat_buff_t>( effect.item -> player, "hurricane_spell", spell );
  spell_buff->set_activated( false );

  new hurricane_spell_proc_t( effect, mh_buff, oh_buff, spell_buff );

}

void enchants::executioner( special_effect_t& effect )
{
  const spell_data_t* spell = effect.item -> player -> find_spell( effect.spell_id );
  stat_buff_t* buff = static_cast<stat_buff_t*>( buff_t::find( effect.item -> player, tokenized_name( spell ) ) );

  if ( ! buff )
  {
    buff = make_buff<stat_buff_t>( effect.item -> player, tokenized_name( spell ), spell );
    buff->set_activated( false );
  }

  effect.name_str = tokenized_name( spell );
  effect.ppm_ = 1.0;

  effect.custom_buff = buff;

  new dbc_proc_callback_t( effect.item, effect );
}

// BracketSim legacy compatibility: Enchant Weapon - Crusader, enchant 1900.
//
// the author, 12 September 2026: "make sure crusader works, if not code it into the
// engine". It did not work. Measured on a level 30 Fury warrior before this,
// 200 iterations: 246.2 dps with the enchant and 245.9 without, and no
// holy_strength anywhere in the buff list.
//
// The data is all present and the wiring was not. The enchant's ench_type is
// ITEM_ENCHANTMENT_COMBAT_SPELL and its ench_prop is 20007, Holy Strength -
// "Increases Strength by $s1 for 15 sec" - and the generic chance-on-hit path
// hands that spell id to initialize_special_effect. But 20007 is the BUFF, not
// a driver: it carries no proc chance and no RPPM, so the generic initializer
// produced an effect that could never fire.
//
// Holy Strength is worth having at these brackets specifically because its
// max_scaling_level is 25. A level 30 warrior carries about 74 strength and the
// buff grants roughly 37, so this is not a rounding error.
//
// THE RATE IS CARRIED OVER, NOT MEASURED - the same standing caveat as the five
// chance-on-hit weapons (STATE.md open item 10). Crusader was 1 PPM for its
// whole life and nothing in this build's data carries a rate, so 1 PPM is what
// it gets, through the engine's own real-PPM code exactly as enchants::
// executioner does.
void enchants::crusader( special_effect_t& effect )
{
  // 12 Nov 2026, the author (in game): "It just doesn't proc above 49". The tooltip reads "Has a reduced effect for players
  // above level 49"; in game a character above 49 gets no Holy Strength at all, so the enchant does nothing there.
  if ( effect.item->player->true_level > 49 )
  {
    effect.type = SPECIAL_EFFECT_NONE;
    return;
  }

  const spell_data_t* spell = effect.item->player->find_spell( effect.spell_id );
  // One Holy Strength per hand (9 Oct 2026): in game a Crusader on each weapon gives two separate buffs, both up at once
  // (a Fury warrior's log: a second applybuff 8.6 s after the first, no removal between). One shared buff only refreshed.
  std::string name = tokenized_name( spell );
  if ( effect.item->slot == SLOT_OFF_HAND )
    name += "_oh";
  auto buff = static_cast<stat_buff_t*>( buff_t::find( effect.item->player, name ) );

  if ( !buff )
  {
    buff = make_buff<stat_buff_t>( effect.item->player, name, spell );
    buff->set_activated( false );
  }

  effect.name_str     = name;
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  // Old-style PPM, not real PPM. `ppm_` positive is the per-hit conversion
  // `ppm * weapon_speed / 60`, which is exactly how a Classic PPM enchant
  // worked: every landed melee hit rolls, so an ability that strikes more often
  // procs it more often. Real PPM (a negative `ppm_` here) would flatten that,
  // and flattening it is the thing the author already corrected this port on once -
  // "chance on hit mechanics are near 100% for fury warriors, due to the
  // whirlwind interaction".
  //
  // Measured after this was wired up, level 30 Fury, 500 iterations: 4.6 fresh
  // applications and 46 refreshes in a 300 second fight, 91.6% uptime, 245.8 ->
  // 323.3 dps. That uptime is high because Fury lands a great many hits, and it
  // is the behaviour he described rather than a bug.
  //
  // 8 October 2026: as a flat chance per hit at the enchanted weapon's speed. Through `ppm_` the engine read an
  // ability with no weapon (Thunder Clap, poisons, a monk's kicks) at a 1.5 second "cast time" - 2.5% a hit instead
  // of 6% on a 3.6 second weapon.
  {
    const weapon_t* w = effect.item ? effect.item->weapon() : nullptr;
    // 13 Oct 2026, measured: ten of the author's raid logs (14 Sep - 12 Oct, gear read from COMBATANT_INFO), 33 player-raids,
    // 19,094 Crusader procs; per hit with no other hit within 40 ms, several targets counted per target. One-handers
    // (2.6 sec; Protection warriors and paladins): 4.17% a hit over 39,792 hits = 0.96 PPM. Fury on two 3.6 sec
    // two-handers: 6.68% over 47,007 hits = 1.11 PPM. Shield Slam, Devastator and Consecration ticks never roll it.
    const bool two_hander = w && w->group() == WEAPON_2H;
    effect.proc_chance_ = ( two_hander ? 1.11 : 0.96 )
                          * ( ( w && w->swing_time > timespan_t::zero() ) ? w->swing_time.total_seconds() : 2.6 ) / 60.0;
    effect.ppm_         = 0;
  }
  /* the hand rule now lives in chance_on_hit_cb_t, which also lets abilities roll */
  effect.custom_buff  = buff;

  static_cast<chance_on_hit_cb_t*>( chance_on_hit( effect ) )->melee_range_only = true;
}

void enchants::meta_gem_effect( special_effect_t& effect )
{
  effect.player->parse_passive_item_effect( effect.driver () );
}

/*
 * BracketSim tempus1208 (8 Dec 2026, the author's level 70 Affliction log: Tempus Repit twice in a 145 s dummy pull, the sim
 * never). Sinister Primal Diamond (gem 95347, enchant 5033): driver 137592 "Haste Trigger" carries the rate (1.35 RPPM
 * with per-spec modifiers, 3 s cooldown) and triggers 137590 Tempus Repit, "Increases your haste by 30% for 10 sec". Its
 * aura is Modify Spell Speed% (65), which the generic builder cannot turn into a buff ("No constructible buff or
 * action"), so the gem simulated as its Crit alone. The buff is a percent haste buff, the driver keeps its own rate,
 * flags and cooldown.
 */
static void sinister_primal_diamond( special_effect_t& effect )
{
  const spell_data_t* tempus = effect.player->find_spell( 137590 );
  buff_t* b = buff_t::find( effect.player, "tempus_repit" );
  if ( !b )
    b = make_buff( effect.player, "tempus_repit", tempus )
            ->set_default_value( tempus->effectN( 1 ).percent() )
            ->set_pct_buff_type( STAT_PCT_BUFF_HASTE );
  effect.custom_buff = b;
  new dbc_proc_callback_t( effect.player, effect );
}

// Profession perks =========================================================

struct engineering_effect_t : public action_t
{
  engineering_effect_t( player_t* p, const std::string& name ) :
    action_t( ACTION_USE, name, p )
  {
    background = true;
    callbacks = false;
    // All engineering on-use addons share a cooldown with potions.
    cooldown = p -> get_cooldown( "potion" );
  }

  // Use similar cooldown handling to potions, see sc_consumable.cpp dbc_potion_t
  void update_ready( timespan_t cd_duration ) override
  {
    // If the player is in combat, just make a very long CD
    if ( player -> in_combat )
      cd_duration = sim -> max_time * 3;
    else
      cd_duration = cooldown -> duration;

    action_t::update_ready( cd_duration );
  }

  result_e calculate_result( action_state_t* /* state */ ) const override
  { return RESULT_HIT; }

  void execute() override
  {
    action_t::execute();
    if ( sim -> log ) sim -> out_log.printf( "%s performs %s", player -> name(), name() );
  }
};

struct nitro_boosts_action_t : public engineering_effect_t
{
  buff_t* buff;

  nitro_boosts_action_t( player_t* p ) :
    engineering_effect_t( p, "nitro_boosts" )
  {
    buff = make_buff( p, "nitro_boosts", p->find_spell( 54861 ) )->set_movement_speed_buff_from_data();
  }

  void execute() override
  {
    engineering_effect_t::execute();

    buff->trigger();
  }
};

struct grounded_plasma_shield_t : public engineering_effect_t
{
  absorb_buff_t* buff;

  grounded_plasma_shield_t( player_t* p ) :
    engineering_effect_t( p, "grounded_plasma_shield" )
  {
    buff = make_buff<absorb_buff_t>( p, "grounded_plasma_shield", p -> find_spell( 82626 ) );
    buff->set_cooldown( timespan_t::zero() );
  }

  void execute() override
  {
    engineering_effect_t::execute();

    buff -> trigger();
  }
};

void profession::nitro_boosts( special_effect_t& effect )
{
  effect.type = SPECIAL_EFFECT_USE;
  effect.execute_action = new nitro_boosts_action_t( effect.item -> player );
}

void profession::grounded_plasma_shield( special_effect_t& effect )
{
  effect.type = SPECIAL_EFFECT_USE;
  effect.execute_action = new grounded_plasma_shield_t( effect.item -> player );
}

void profession::zen_alchemist_stone( special_effect_t& effect )
{
  struct zen_alchemist_stone_callback : public dbc_proc_callback_t
  {
    stat_buff_t* buff_str;
    stat_buff_t* buff_agi;
    stat_buff_t* buff_int;

    zen_alchemist_stone_callback( const item_t* i, const special_effect_t& data ) :
      dbc_proc_callback_t( i -> player, data )
    {
      const spell_data_t* spell = listener -> find_spell( 105574 );

      struct common_buff_t : public stat_buff_t
      {
        common_buff_t( player_t* p, const std::string& n, stat_e stat, const spell_data_t* spell, const item_t* item ) :
          stat_buff_t ( p, "zen_alchemist_stone_" + n, spell, item )
        {
          double value = spell -> effectN( 1 ).average( *item );
          add_stat( stat, value );
          set_duration( p -> find_spell( 60229 ) -> duration() );
          set_chance( 1.0 );
          set_activated( false );
        }
      };

      buff_str = make_buff<common_buff_t>( listener, "str", STAT_STRENGTH, spell, effect.item );
      buff_agi = make_buff<common_buff_t>( listener, "agi", STAT_AGILITY, spell, effect.item );
      buff_int = make_buff<common_buff_t>( listener, "int", STAT_INTELLECT, spell, effect.item );
    }

    void execute( const spell_data_t*, player_t*, action_state_t* /* state */ ) override
    {
      if ( listener -> strength() > listener -> agility() )
      {
        if ( listener -> strength() > listener -> intellect() )
          buff_str -> trigger();
        else
          buff_int -> trigger();
      }
      else if ( listener -> agility() > listener -> intellect() )
        buff_agi -> trigger();
      else
        buff_int -> trigger();
    }
  };

  maintenance_check( 450 );

  new zen_alchemist_stone_callback( effect.item, effect );
}

void profession::draenor_philosophers_stone( special_effect_t& effect )
{
  struct draenor_philosophers_stone_callback : public dbc_proc_callback_t
  {
    stat_buff_t* buff_str;
    stat_buff_t* buff_agi;
    stat_buff_t* buff_int;

    draenor_philosophers_stone_callback( const item_t* i, const special_effect_t& data ) :
      dbc_proc_callback_t( i -> player, data )
    {
      const spell_data_t* spell = listener -> find_spell( 157136 );

      struct common_buff_t : public stat_buff_t
      {
        common_buff_t( player_t* p, const std::string& n, stat_e stat, const spell_data_t* spell, const item_t* item ) :
          stat_buff_t ( p, "draenor_philosophers_stone_" + n, spell, item )
        {
          double value = spell -> effectN( 1 ).average( *item );
          add_stat( stat, value );
          set_duration( p -> find_spell( 60229 ) -> duration() );
          set_chance( 1.0 );
          set_activated( false );
        }
      };


      buff_str = make_buff<common_buff_t>( listener, "str", STAT_STRENGTH, spell, data.item );
      buff_agi = make_buff<common_buff_t>( listener, "agi", STAT_AGILITY, spell, data.item );
      buff_int = make_buff<common_buff_t>( listener, "int", STAT_INTELLECT, spell, data.item );
    }

    void execute( const spell_data_t*, player_t*, action_state_t* ) override
    {
      if ( listener->strength() > listener->agility() )
      {
        if ( listener->strength() > listener->intellect() )
          buff_str->trigger();
        else
          buff_int->trigger();
      }
      else if ( listener->agility() > listener->intellect() )
        buff_agi->trigger();
      else
        buff_int->trigger();
    }
  };

  maintenance_check( 620 );

  new draenor_philosophers_stone_callback( effect.item, effect );
}

// TODO: Ratings
[[maybe_unused]] void set_bonus::passive_stat_aura( special_effect_t& effect )
{
  const spell_data_t* spell = effect.player -> find_spell( effect.spell_id );
  stat_e stat = STAT_NONE;
  // Sanity check for stat-giving aura, either stats or aura type 465 ("bonus armor")
  if ( spell -> effectN( 1 ).subtype() != A_MOD_STAT || spell -> effectN( 1 ).subtype() == A_MOD_BONUS_ARMOR )
  {
    effect.type = SPECIAL_EFFECT_NONE;
    return;
  }

  if ( spell -> effectN( 1 ).subtype() == A_MOD_STAT )
  {
    if ( spell -> effectN( 1 ).misc_value1() >= 0 )
    {
      stat = static_cast< stat_e >( spell -> effectN( 1 ).misc_value1() + 1 );
    }
    else if ( spell -> effectN( 1 ).misc_value1() == -1 )
    {
      stat = STAT_ALL;
    }
  }
  else
  {
    stat = STAT_BONUS_ARMOR;
  }

  double amount = util::round( spell -> effectN( 1 ).average( effect.player, std::min( MAX_LEVEL, effect.player -> level() ) ) );

  effect.player -> passive.add_stat( stat, amount );
}

// Items ====================================================================

// BracketSim legacy compatibility ==========================================
//
// Modern item data still exposes these effects, but upstream SimC no longer
// initializes ItemEffect entries with the CHANCE_ON_HIT trigger type and the
// custom Tiny Abomination implementation was removed after Cataclysm. Keep
// the live spell scaling while restoring the historically verified mechanics.

// CHANCE ON HIT IS NOT REAL PPM.
//
// Every item in this group has ItemEffect type 2, ITEM_SPELLTRIGGER_CHANCE_ON_HIT:
// the game rolls once for EVERY hit that lands. SimulationCraft's `ppm_` is the
// other thing entirely - a real-PPM proc, normalised so that a fixed number of
// procs arrive per MINUTE however often you swing. The two agree on a character
// doing nothing but auto-attacking, and diverge completely on anything that
// lands more than one hit per cast.
//
// the author, 10 September 2026: "chance on hit mechanics are near 100% for fury
// warriors, due to the whirlwind interaction, same for monks rushing jade wind
// and spinning crane kick". That is the whole difference: under `ppm_` a
// Whirlwind into eight targets is worth exactly as much as one into one.
//
// Proven, not assumed. In the author's own level 30 combat log (a test character, a death
// knight in Naxxramas) Shadowmourne handed over TWO Soul Fragments in the same
// millisecond off one Blood Boil that struck two targets, and 25 fragments
// across 22 separate instants. `ppm_` rolls once against elapsed time and has no
// way to produce two stacks at one timestamp, so the PPM model is ruled out by
// the log rather than by argument. Evidence:
//   bracketsim-local/audits/2026-09-10-shadowmourne-ramp.py
//
// THE MODEL IS SHARED; THE RATES ARE NOW CITED. SimulationCraft's own real-PPM
// code turns a PPM into a per-attempt chance with `ppm * weapon_speed / 60`, so
// applying that same conversion here keeps the auto-attack rate these items
// already had - the case the old model got right - while letting every extra hit
// roll, which is the case it got wrong.
//
// Nothing in this build's data carries a chance or a PPM for a chance-on-hit
// item: the ItemEffect row is id/spell/item/index/type and a cooldown, and no
// more. The rates below used to be the port's own assumptions for that reason.
// They are no longer: wowsims research a PPM per item, and
// `read-wowsims-procs.mjs` records each one with the file and line it came from
// in `fixtures/wowsims-proc-rates.json`. Every call below now cites that file.
//
// the author, 18 September 2026: *"for jackhammer we have the answer for chance on hit
// mechanics from wowsims, which was implemented yesterday onto other similiar
// weapons"*.
//
// Cross-checking the coded values against it found one that was WRONG rather
// than merely uncited: Thunderfury was carrying the same 1.0 every other weapon
// had been given, and wowsims give it 6.0 - six times the rate. See
// item::thunderfury.
//
// An item wowsims do not cover keeps its assumption and says so.
//
// A retail log can still overrule them - they simulate Classic and this project
// simulates retail - but only when the log measures the rate directly. Splitting
// a warrior's damage events into main hand and off hand is NOT direct: it read
// Bonereaver's Edge at 2.76 PPM in one hand and 2.03 in the other, and the real
// answer is wowsims' 2.0. See item::bonereavers_edge.
static double chance_on_hit_from_ppm( double ppm, double weapon_speed_seconds )
{
  return ppm * weapon_speed_seconds / 60.0;
}

// One buff per name, and one callback per driver.
//
// These initializers run from initialize_special_effect_2, and the Jackhammer
// was reaching it twice: the report listed "jackhammer_haste/jackhammer_haste"
// under CONSTANT buffs on a Fury warrior - two ten second haste buffs stacked
// into permanent uptime by two independent proc callbacks. Whatever puts the
// driver in front of the initializer twice, creating the buff a second time is
// this function's own doing, so it is this function that refuses.
//
// buff_t::find returns the existing buff if the player already has one under
// this name, and a non-null return also means the callback has already been
// built, so both are skipped together.
static bool already_built( special_effect_t& effect )
{
  if ( buff_t* existing = buff_t::find( effect.player, effect.name_str ) )
  {
    effect.custom_buff = existing;
    return true;
  }
  return false;
}

// BracketSim: Death's Verdict and Death's Choice - the Trial of the Crusader
// melee trinkets, items 47115 and 47131 and their ten man twins.
//
// Naming the trigger spell was enough to make the proc exist, and not enough to
// make it right. Buff 67703 carries "Stat: Agi", so the generic builder handed a
// fury warrior AGILITY - measured, on a level 60 carrier: `stat=Agi` for both a
// warrior and a rogue. The tooltip is explicit about what the game does: "Your
// highest stat is always chosen".
//
// So the stat is the player's, not the spell's. Everything else stays with the
// data - the 35% chance, the 45 second internal cooldown and the proc flags all
// come from the driver, and the amount is the buff's own effect scaled to the
// item's level.
// BracketSim: Chillpike, item 13148 - and the chance-on-hit rate question.
//
// the author, 17 September 2026: *"the problem with chance on hit is on some specs it
// can proc an absurd amount per minute compared to others so I don't know the
// best approach to this, look into 'wowsims'"*.
//
// THE MODEL IS ALREADY AGREED. wowsims/classic `PPMManager`
// (sim/core/attack.go) sets `procChance = weaponSpeed * ppm / 60` and rolls it
// on every landed hit. `action_t::ppm_proc_chance` here calls
// `weapon->proc_chance_on_swing( PPM )`, which is that same conversion. So a
// spec that lands more hits does proc more, deliberately, in both engines.
//
// What wowsims adds, and worth copying if a proc ever chains here, is
// `SpellFlagSuppressWeaponProcs` on the proc's own damage.
//
// THE RATE IS CITED, NOT ASSUMED, which is the part this project has never had
// for these weapons: wowsims/classic sim/common/item_effects.go:781 gives
// Chillpike **1.0 PPM**. Setting `ppm_` rather than a precomputed chance means
// the rate follows the weapon's real speed instead of one baked in per item -
// an improvement on the older handlers above, which hard-code a speed.
//
// Spell 19260 is both the driver and the damage, so it is its own trigger.
// BracketSim: Molten Ironfoe, item 231398.
//
// The driver, 469933, carries everything except a pointer to what it does: real
// PPM 15 with a haste multiplier, a two second internal cooldown, and white and
// yellow melee and ranged proc flags. The DAMAGE is in the driver's own two
// Dummy effects, and its description spells that out - "unleash a Molten Strike
// dealing ${$<rolemult>*($s1+$s2)} Fire damage" - so effect 1 plus effect 2,
// each scaled to the item, is the number.
//
// ONE SIMPLIFICATION, RECORDED. `$<rolemult>` is a role multiplier selected by a
// long list of specialisation auras in the spell's variable string. It is not
// applied here, so a spec the multiplier would favour is under-counted rather
// than over-counted. Nothing in the spell data says what the multiplier IS, only
// which auras select it, and inventing a number is exactly what AGENTS.md rule 1
// forbids.
void item::molten_ironfoe( special_effect_t& effect )
{
  struct molten_strike_t : public generic_proc_t
  {
    molten_strike_t( const special_effect_t& e ) : generic_proc_t( e, "molten_strike", e.driver() )
    {
      base_dd_min = base_dd_max = e.driver()->effectN( 1 ).average( e.item )
                                + e.driver()->effectN( 2 ).average( e.item );
      school = SCHOOL_FIRE;
    }
  };

  if ( effect.player->find_action( "molten_strike" ) )
    return;

  effect.execute_action = create_proc_action<molten_strike_t>( "molten_strike", effect );
  new dbc_proc_callback_t( effect.item, effect );
}

/*
 * NO'KALED, THE ELEMENTS OF DEATH (77188 / 78472 / 78481; drivers 107786 normal, 109866 LFR, 109873 heroic), 13 Nov 2026,
 * old-expansion item audit. The driver is a Dummy aura, 7% on White + Yellow Melee: "a chance to blast your enemy with
 * Fire, Shadow, or Frost". It was registered as "<shadowblast>Trigger", which gave Shadowblast only and rolled on EVERY
 * melee hit, off-hand swings included: a level 35 Outlaw rogue with it in the main hand rolled ~240 times a minute
 * (58.6 main-hand + 58.4 off-hand swings, poison, Main Gauche, abilities) for 17.0 blasts a minute. Each proc now casts
 * one of the three blasts at random (same damage, their own school), as the original 4.3 engine did.
 *
 * [SUPERSEDED 14 Nov 2026: OWN HAND, abilities only, 18% - see nokaled() below.] EITHER HAND (13 Nov 2026, the author asked why it could not proc from the other hand). The first version of this fix took the
 * engine's default own-hand rule (an auto attack rolls a weapon proc only for the hand holding it), which is upstream
 * SimulationCraft's and the 4.3 original's model, not something a log showed. the author's logs disproved that default for the
 * three old weapons measured with a proc aura like this one - Heartrazor, Eskhandar's Right Claw and Bryntroll (Bryntroll:
 * 60 Drain Lifes from 302 hits with one in each hand; own hand gives ~36, either hand ~68) - and no log has No'Kaled. So
 * it rolls on every landed melee hit of either hand, as those do; the rest of the chance-on-hit rules still apply.
 */
struct nokaled_blast_t : public generic_proc_t
{
  std::vector<action_t*> blasts;
  nokaled_blast_t( const special_effect_t& e, unsigned fire, unsigned shadow, unsigned frost )
    : generic_proc_t( e, "nokaled", spell_data_t::nil() )
  {
    callbacks = may_crit = may_miss = harmful = false;
    quiet = background = true;
    for ( auto [ name, id ] : { std::pair{ "flameblast", fire }, std::pair{ "shadowblast", shadow },
                                std::pair{ "iceblast", frost } } )
      blasts.push_back( create_proc_action<generic_proc_t>( name, e, e.player->find_spell( id ) ) );
  }
  void execute() override
  {
    blasts[ rng().range( blasts.size() ) ]->execute_on_target( target );
  }
};

static void nokaled( special_effect_t& effect )
{
  unsigned fire = 107785, shadow = 107787, frost = 107789;  // normal
  if ( effect.spell_id == 109866 )
    fire = 109871, shadow = 109867, frost = 109869;  // LFR
  else if ( effect.spell_id == 109873 )
    fire = 109872, shadow = 109868, frost = 109870;  // heroic

  effect.name_str     = "nokaled";
  // ABILITIES ONLY (14 Nov 2026 evening): the driver carries "Only Proc From Class Abilities" (attribute 415), and a
  // Vengeance log with No'Kaled in both hands shows 0 blasts after 587 lone auto attacks.
  effect.proc_flags_  = PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  effect.disable_buff();
  effect.execute_action = create_proc_action<nokaled_blast_t>( "nokaled", effect, fire, shadow, frost );
  // OWN HAND, 18% (14 Nov 2026, the author: the either-hand rule "needs to be proven not assumed"). A level 35 Havoc with
  // heroic No'Kaled in the main hand (WarcraftLogs MD34WcTLNjba2vGk, 5 fights, gear read per fight; each blast lands
  // 16-100 ms after the hit that rolled it): 0 blasts after 182 off-hand Chaos Strike / Annihilation hits, 25 after 120
  // main-hand ones with no other hit within 110 ms (20.8%); 118 blasts / ~700 main-hand weapon hits = 17% overall. The
  // driver's 7% is not this client's rate. The 13 Nov either-hand rule (above) was inferred from other weapons, whose own
  // logs now show own hand too (see Heartrazor).
  effect.proc_chance_ = 0.18;
  if ( auto cb = dynamic_cast<chance_on_hit_cb_t*>( chance_on_hit( effect ) ) )
    cb->chance_on_hit_item = false;  // an equip aura (trigger 1), not a "Chance on hit" item
}

void item::chillpike( special_effect_t& effect )
{
  effect.name_str     = "frost_blast";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  effect.ppm_         = 1.0;
  effect.proc_chance_ = 0;
  /* the hand rule now lives in chance_on_hit_cb_t, which also lets abilities roll */

  if ( effect.player->find_action( effect.name_str ) )
    return;

  effect.execute_action = create_proc_action<generic_proc_t>( effect.name_str, effect, effect.driver() );
  chance_on_hit( effect );
}

void item::deaths_verdict( special_effect_t& effect )
{
  // The driver does not point at its buff, so say which one it is: 67703 for the
  // normal trinkets, 67772 for the heroic ones.
  if ( effect.trigger_spell_id == 0 )
    effect.trigger_spell_id = effect.spell_id == 67771 ? 67772 : 67703;

  effect.name_str = "paragon";
  if ( already_built( effect ) )
    return;

  const spell_data_t* trigger = effect.trigger();
  auto buff = make_buff<stat_buff_t>( effect.player, effect.name_str, trigger, effect.item );
  buff->set_stat( effect.player->convert_hybrid_stat( STAT_STR_AGI ),
                  trigger->effectN( 1 ).average( effect.item ) );
  effect.custom_buff = buff;

  new dbc_proc_callback_t( effect.item, effect );
}

// BracketSim: Goblet of Nightmarish Ichor, item 139324 (7 Oct 2026). Registered upstream as "222027Trigger", but the
// Versatility buff (222027) carries 0 - the amount is the DRIVER's second effect (222015: Modify Rating, secondary
// rating scaled to the item) - so the buff had no stats and was never built. "Taking damage ... creates a Nightmare
// Ichor nearby. Absorbing the Ichor increases your Versatility": a tank who is hit, picks it up.
void item::goblet_of_nightmarish_ichor( special_effect_t& effect )
{
  effect.trigger_spell_id = 222027;
  effect.name_str         = "nightmarish_ichor";
  if ( already_built( effect ) )
    return;

  auto buff = make_buff<stat_buff_t>( effect.player, effect.name_str, effect.trigger(), effect.item );
  buff->set_stat( STAT_VERSATILITY_RATING, effect.driver()->effectN( 2 ).average( effect.item ) );
  effect.custom_buff = buff;

  new dbc_proc_callback_t( effect.item, effect );
}

// BracketSim: Ceaseless Swarmgland, item 219316 (7 Oct 2026) - no upstream handler. "Taking damage has a high chance
// to retaliate against attackers, inflicting $s1 x 6 Nature damage over 6 sec": driver 443545 (6 RPPM, damage-taken
// flags), the DoT 450969 (a tick every 1 sec), $s1 = the driver's first effect scaled to the item. The proc is aimed
// at the attacker (dbc_proc_callback_t::trigger, 4 Oct 2026). Its damage-reduction half is defensive.
void item::ceaseless_swarmgland( special_effect_t& effect )
{
  auto dot = create_proc_action<generic_proc_t>( "ceaseless_swarm", effect, effect.player->find_spell( 450969 ) );
  dot->base_td = effect.driver()->effectN( 1 ).average( effect.item );
  effect.execute_action = dot;

  new dbc_proc_callback_t( effect.item, effect );
}

// BracketSim: Sepulcher's Savior, item 189584 (7 Oct 2026) - no upstream handler. Two modes, 366059 marking Offense:
// Offense - "Deal $s2 Cosmic damage to melee attackers" (366057 effect 2, 0.5 sec internal cooldown, melee-taken flags);
// Defense - more Block. The 90 sec use (366061) in Offense deals $s4 Cosmic damage (366057 effect 4) and switches to
// Defense; in Defense it shields the most injured party member (not modelled) and switches back. Starts in Offense,
// the damage mode; a list that presses the use on cooldown alternates hit / shield as the item does.
static buff_t* sepulchers_savior_offense( player_t* p )
{
  if ( buff_t* b = buff_t::find( p, "sepulchers_savior_offense" ) )
    return b;
  buff_t* b = make_buff( p, "sepulchers_savior_offense", p->find_spell( 366059 ) )->set_duration( timespan_t::zero() );
  p->register_combat_begin( [ b ]( player_t* ) { b->trigger(); } );
  return b;
}

void item::sepulchers_savior( special_effect_t& effect )
{
  buff_t* offense = sepulchers_savior_offense( effect.player );
  auto thorns = create_proc_action<generic_proc_t>( "sepulchers_savior_thorns", effect, effect.player->find_spell( 366061 ) );
  thorns->base_dd_min = thorns->base_dd_max = effect.driver()->effectN( 2 ).average( effect.item );
  thorns->cooldown->duration = timespan_t::zero();
  effect.execute_action = thorns;

  auto cb = new dbc_proc_callback_t( effect.item, effect );
  cb->activate_with_buff( offense, true );
}

void item::sepulchers_savior_use( special_effect_t& effect )
{
  struct savior_use_t : public generic_proc_t
  {
    buff_t* offense;
    savior_use_t( const special_effect_t& e, buff_t* b ) : generic_proc_t( e, "sepulchers_savior", e.player->find_spell( 366061 ) ), offense( b )
    {
      base_dd_min = base_dd_max = e.player->find_spell( 366057 )->effectN( 4 ).average( e.item );
    }

    void execute() override
    {
      if ( offense->check() )
      {
        generic_proc_t::execute();
        offense->expire();
      }
      else
      {
        // Defense: the shield goes to the most injured party member - not modelled - and the item returns to Offense.
        offense->trigger();
        cooldown->start();
      }
    }
  };

  effect.execute_action = create_proc_action<savior_use_t>( "sepulchers_savior", effect, sepulchers_savior_offense( effect.player ) );
}

void item::jackhammer( special_effect_t& effect )
{
  effect.name_str    = "jackhammer_haste";
  effect.proc_flags_ = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  // The Jackhammer, item 9423, is a 3.6 second two-hander. 1.0 PPM at that speed
  // is one proc per 16.7 swings, so 6% per hit.
  //
  // RATE: wowsims/classic sim/common/item_effects.go:2358,
  // `CreateWeaponProcAura(TheJackhammer, "The Jackhammer", 1.0, ...)`. The value
  // this port had assumed turned out to be the researched one.
  effect.proc_chance_ = chance_on_hit_from_ppm( 1.0, 3.6 );
  effect.ppm_        = 0;
  /* the hand rule now lives in chance_on_hit_cb_t, which also lets abilities roll */

  if ( already_built( effect ) )
    return;

  auto buff = make_buff<stat_buff_t>( effect.player, effect.name_str, effect.driver(), effect.item );
  buff->set_chance( 1.0 );
  effect.custom_buff = buff;

  chance_on_hit( effect );
}

// BracketSim: Heartrazor (29962) and The Untamed Blade (19334), 23 September 2026.
//
// the author asked why Heartrazor never won level 30 Assassination's main hand. It was
// simulated - as a stat stick. Its driver 36041 IS the buff (Mod Attack Power,
// 10 sec, proc flags white and yellow melee, proc chance "101%", the marker that
// the rate lives elsewhere): the Jackhammer shape above, so the generic builder
// found no trigger and built nothing, and the item register filed it "not damage"
// because its tooltip reads "Increases attack power" without "your". The
// Untamed Blade's driver 23719 (Untamed Fury, +Strength, 8 sec) is the same.
//
// RATES (23 Sep; the author's logs replaced Heartrazor's 1.0 on 14 Nov with 1.17 PPM own hand + main-hand poison hits, and
// confirmed the Untamed Blade's 1.0 own hand - see item::heartrazor), first cited as Jackhammer's is: wowsims/tbc sim/common/melee_items.go,
// `NewPPMManager(1.0, procMask)` for Heartrazor on its own hand's hits;
// wowsims/classic sim/common/item_effects.go, `CreateWeaponProcAura(
// TheUntamedBlade, "The Untamed Blade", 1.0, ...)` - the original rate (their
// 0.55 is Season of Discovery's, not this game's). The AMOUNTS are this client's
// own scaled values, read by stat_buff_t from the driver, like every other stat.
//
// A second copy (a dual-wielded Heartrazor) shares the buff but gets its own
// roll, as each hand's proc did.
// 14 Nov 2026: poison hits roll the MAIN-HAND item (whichever hand applied the poison), never the off-hand one - see
// chance_on_hit_cb_t (Outlaw, Right Claw) and Heartrazor. Only for items measured so.
static void main_hand_poison_rolls( special_effect_t& effect, buff_t* buff, double chance )
{
  if ( !buff || !effect.item || effect.item->slot != SLOT_MAIN_HAND || !effect.player )
    return;
  player_t* p = effect.player;
  p->bracketsim.poison_hit_listeners.push_back( [ p, buff, chance ]( player_t*, const weapon_t* ) {
    if ( p->rng().roll( chance ) )
      buff->trigger();
  } );
}

static void weapon_stat_proc( special_effect_t& effect, const std::string& name, double ppm,
                              double fallback_speed, bool any_hand = false, double chance_per_hit = 0 )
{
  effect.name_str     = name;
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  const weapon_t* w   = effect.item ? effect.item->weapon() : nullptr;
  const double speed  = ( w && w->swing_time > timespan_t::zero() ) ? w->swing_time.total_seconds()
                                                                     : fallback_speed;
  effect.proc_chance_ = chance_per_hit > 0 ? chance_per_hit : chance_on_hit_from_ppm( ppm, speed );
  effect.ppm_         = 0;

  if ( !already_built( effect ) )
  {
    auto buff = make_buff<stat_buff_t>( effect.player, effect.name_str, effect.driver(), effect.item );
    buff->set_chance( 1.0 );
    effect.custom_buff = buff;
  }

  auto cb = static_cast<chance_on_hit_cb_t*>( chance_on_hit( effect ) );
  if ( any_hand )
    cb->hand = nullptr;
}

/*
 * [SUPERSEDED 14 Nov 2026: own hand - the current rule is the last note above item::heartrazor.]
 * 12 Oct 2026, an Assassination dummy log (Heartrazor main hand, Heartpierce off hand, 303.5 s, WarcraftLogs
 * RYxbPkBLXqAV6Ndp): 37 Heartrazor procs from 914 landed weapon hits - 4.05% a hit, either hand. Hits that also landed a
 * Deadly Poison procced it at the same rate as clean ones (3.45% vs 3.76%), so poisons do not roll it. Main hand only it
 * would need 7.9% a hit; the sim had 17.6 procs (44% uptime) against 37 (60.5%) in game. 1.35 PPM x 1.8 sec = 4.05%.
 */
// 12 Oct 2026, second log (the author's a test character, Heartrazor OFF hand, 120.6 s): 6 procs from 306 landed weapon hits, all on
// hits without a poison. Both logs pooled: 43 procs / 1,220 hits = 3.52% a hit, either hand (1.17 PPM x 1.8 sec).
// OWN HAND, RATES REFITTED (14 Nov 2026, the author: "that "either hand" rule needs to be proven not assumed"). the author's
// raid logs with each fight's own gear (WarcraftLogs combatant info per fight; raw logs per COMBATANT_INFO), hands fixed
// by spell id (Fury's main-hand and off-hand Raging Blow / Whirlwind / Execute halves, Bloodthirst main hand only), hits
// with no hit of the other hand within 20 ms: the item never procs from the other hand - Destiny (main hand) 1 of 744
// off-hand hits vs 9.3% of its own; Singing Crystal Axe (off hand) 3 of 2,009 main-hand hits (raw logs 0 of 774); The
// Untamed Blade (main hand) 3 of 914 (raw logs 1 of 37). Heartrazor (same-speed daggers, so swings split by size, only
// those far from the cut): 0 of 403 clear off-hand swings vs 4.1% of clear main-hand ones (the 13 Sep dummy: 0 of 96).
// The earlier either-hand reading came from fights where the wearer had swapped weapons (two Untamed Blades, or the blade
// in the other hand) under a gear row read from one fight. RATE = procs / own-hand landed hits on single-target fights
// (that hand's spell-id hits + half the swings + half of Rampage): Untamed Blade 408 / 5,238 = 7.8% (1.37 PPM x 3.4 sec),
// Destiny 981 / 11,756 = 8.3% (all fights; 1.38 PPM x 3.6), Singing Crystal Axe 587 / 9,985 = 5.9% (0.98 PPM x 3.6),
// Heartrazor 97 / 1,321 = 7.3% (raid + dummy; 2.33 PPM x 1.8 = 7.0%, the raid's single-target value).
// RATES RE-PROVEN, 14 Nov 2026 evening (the refit above was wrong: it counted only weapon hits as rolls, and procs are
// logged at an ability's cast). Each item, lone own-hand hits (no other hit within 120 ms, proc within 100 ms), single
// target: Untamed Blade (Fury, swings split by size) Bloodthirst 90/1,580, Rampage 134/2,188, main-hand swings 37/863 =
// 5.7% = the old 1.0 PPM x 3.4, which also fits the 8 Oct Frost DK dummy (25 in game, 24.4 simmed). Destiny 78/1,440 =
// 5.4% (0.90 PPM x 3.6). Singing Crystal Axe Fury off hand 43/743 + Arms 91/1,368 = 6.35% (1.06 PPM x 3.6).
// Heartrazor (Assassination, main hand; raw logs + raids) 3.3% on lone hits, and 214 procs / (own-hand weapon hits +
// every Deadly Poison hit, 6,125) = 3.5%; weapon hits alone would need 7% - so poison hits roll it (main hand), at
// 1.17 PPM x 1.8 = 3.51%, the old rate. Bryntroll 2 PPM own hand stands (Blood 2H ~12%, Fury main hand 12-17%).
// CURRENT (checked against the code 3 Dec 2026), all own hand: Heartrazor 1.17 PPM + main-hand poison hits; The Untamed
// Blade 1.0, Singing Crystal Axe 1.06, Destiny 0.90 (x their speed); Bryntroll 2.0; the Night Blade family 1.27 + poison.
void item::heartrazor( special_effect_t& effect )
{
  weapon_stat_proc( effect, "heartrazor", 1.17, 1.8 );
  main_hand_poison_rolls( effect, effect.custom_buff, effect.proc_chance_ );
}

/*
 * The Night Blade (31331): "Your attacks have a chance to allow you to gain N critical strike for 10 sec. This effect
 * stacks up to 3 times." (The Dark of Night, 38307 - the author, 12 Oct 2026, Wowhead). Its bonus data lists 38307 as a historical
 * chance-on-hit effect, which only runs because item.cpp is_restored_chance_on_hit lists it.
 * [SUPERSEDED 14 Nov 2026: own hand, 1.27 PPM + poison hits - see night_blade_family.]
 * RATE MEASURED 12 Oct 2026 (the author's level 30 Assassination dummy log, Night Blade main hand, 120.6 s): 12 procs (4
 * applied, 4 stacked, 4 refreshed at 3) from 306 landed weapon hits and 164 Deadly Poison hits. 9 of the 10 procs that
 * follow a weapon hit followed one that also landed a poison (5.9% of those hits vs 0.7% of clean ones), so poison hits
 * roll it, as for Heartpierce: 12 / 470 = 2.55% a roll, every weapon hit either hand and every poison hit. (wowsims/tbc
 * has 2 PPM own hand; 6% on every hit would have given ~18 procs.)
 */
// 2 Nov 2026 (the author): two Night Blades share ONE The Dark of Night buff - the second blade only adds rolls (more uptime),
// unlike two Untamed Blades. A 1 Nov change that gave each blade its own buff was reverted; no log showed two buffs.
/*
 * 5 Nov 2026 (the author: "code in things that aren't in our loot finder"): The Night Blade's successors - The Dusk Blade
 * (43613, The Darkest Night 59043), The Twilight Blade (68163, 95678) and The Gloaming Blade (88149, 127890) - carry the
 * same effect: N critical strike for 10 sec, 3 stacks, chance on hit, and no rate in any source (wowsims has none; the
 * AzerothCore row is 0). ASSUMPTION, labelled: they use The Night Blade's measured rate and poison rule. Each has its own
 * buff (its own spell), and the amount is its own driver's at its item level.
 */
static void night_blade_family( special_effect_t& effect, const std::string& name )
{
  // 14 Nov 2026: OWN HAND, like every chance-on-hit weapon the author's logs could test (see Heartrazor). No log has a Night
  // Blade with its gear known, so this is the measured rule applied, not measured on it. Its 12 Oct dummy log refitted
  // under it: 12 procs / (153 own-hand weapon hits + 164 poison hits) = 3.8% a roll (1.27 PPM x 1.8 sec).
  weapon_stat_proc( effect, name, 1.27, 1.8 );

  buff_t* buff = effect.custom_buff;
  player_t* p = effect.player;
  const double chance = effect.proc_chance_;
  if ( buff && p )
    p->bracketsim.poison_hit_listeners.push_back( [ p, buff, chance ]( player_t*, const weapon_t* ) {
      if ( p->rng().roll( chance ) )
        buff->trigger();
    } );
}

void item::night_blade( special_effect_t& effect ) { night_blade_family( effect, "the_dark_of_night" ); }
static void dusk_blade( special_effect_t& effect )     { night_blade_family( effect, "the_darkest_night" ); }
static void twilight_blade( special_effect_t& effect ) { night_blade_family( effect, "the_deepest_night_twilight" ); }
static void gloaming_blade( special_effect_t& effect ) { night_blade_family( effect, "the_deepest_night" ); }

// [SUPERSEDED 14 Nov 2026: OWN HAND, 1.0 PPM x 3.4 sec - see the notes above item::heartrazor.]
// 8 Oct 2026: The Untamed Blade rolls on every melee hit, either hand, at its own 1 PPM x 3.4 sec rate. A level 30 Fury
// dummy log (Untamed Blade main hand, The Jackhammer off hand): 89 procs from 891 main-hand and 797 off-hand hits - 96
// expected from every hit, 53 from its own hand's - where the sim gave ~43 and 68-75% uptime against 92% in game. A
// two-hander on its own (Frost DK logs) is unchanged: 25 procs in game, 24.4 simmed.
/*
 * TWO UNTAMED BLADES, TWO BUFFS (1 Nov 2026, the author: "they should have their own individual buffs like crusader"). The same
 * proc from two different items is two auras in game - a Crusader on each weapon gives two Holy Strength buffs, both up
 * at once (Fury log, enchants::crusader). Both blades shared one Untamed Fury, so the second blade's procs only refreshed
 * the first's. The off-hand blade now has its own buff (untamed_fury_oh); each keeps its own roll (own hand since 14 Nov).
 * No double-blade wearer is in the author's logs (3 wearers, one blade each); the rule is Crusader's.
 */
void item::untamed_blade( special_effect_t& effect )
{
  const bool off_hand = effect.item && effect.item->slot == SLOT_OFF_HAND;
  weapon_stat_proc( effect, off_hand ? "untamed_fury_oh" : "untamed_fury", 1.0, 3.4 );  // own hand, 14 Nov (see Heartrazor)
}

/*
 * [SUPERSEDED 14 Nov 2026: OWN HAND - Singing Crystal Axe 1.06 PPM, Destiny 0.90 PPM; see the notes above item::heartrazor.]
 * 25 Oct 2026 (a player's report): Singing Crystal Axe (31318, The Blade's Song 38282, +haste 10 s) and Destiny (647,
 * Destiny 17152, +Strength 10 s) were stat sticks - each driver is the buff, the Untamed Blade shape. RATES from the author's
 * raw raid logs (warcraftlogsarchive, a level 30 Fury with Destiny main hand and Singing Crystal Axe off hand, Titan's
 * Grip; this client's logs no longer mark the off-hand swing, so the rate is per landed weapon hit of EITHER hand, the rule
 * the Untamed Blade and Bryntroll logs showed for Fury): Singing Crystal Axe 730 procs (applied or refreshed) from 27,517
 * landed white and yellow hits in 57 fights = 2.65% a hit (0.44 PPM x 3.6 sec); Destiny 1,482 from 30,940 in 68 fights =
 * 4.79% (0.80 PPM x 3.6 sec). The amounts are the client's own scaled values (stat_buff_t from the driver).
 */
void item::singing_crystal_axe( special_effect_t& effect )
{
  weapon_stat_proc( effect, "the_blades_song", 1.06, 3.6 );  // own hand, 14 Nov (see Heartrazor)
}

void item::destiny( special_effect_t& effect )
{
  weapon_stat_proc( effect, "destiny", 0.90, 3.6 );  // own hand, 14 Nov (see Heartrazor)
}

// BracketSim: Blackout Truncheon (27901) and Despair (28573), 23 September 2026 -
// the two chance-on-hit weapons the item register already listed as damage-
// relevant and not implemented. RATES: wowsims/tbc sim/common/melee_items.go -
// Blackout Truncheon `procChance = 1.5 * 0.8 / 60.0` on its own hand's hits
// (0.8 PPM at its 1.5 speed), Blinding Speed 33489 for 10 sec; Despair
// `procChance = 0.5 * 3.5 / 60.0` on any landed melee hit (0.5 PPM at 3.5),
// Impale 34580. Amounts are this client's own scaled values, from the drivers.
void item::blackout_truncheon( special_effect_t& effect )
{
  weapon_stat_proc( effect, "blinding_speed", 0.8, 1.5 );
}

void item::despair( special_effect_t& effect )
{
  effect.name_str     = "impale";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  const weapon_t* w   = effect.item ? effect.item->weapon() : nullptr;
  effect.proc_chance_ = chance_on_hit_from_ppm( 0.5, ( w && w->swing_time > timespan_t::zero() )
                                                        ? w->swing_time.total_seconds() : 3.5 );
  effect.ppm_         = 0;

  if ( effect.player->find_action( effect.name_str ) )
    return;

  effect.execute_action = create_proc_action<generic_proc_t>( effect.name_str, effect, effect.driver() );
  chance_on_hit( effect );
}

// BracketSim: The Lobotomizer (19324, Alterac Valley vendor dagger), 30 October 2026. "Chance on hit: Wounds the target for
// N damage and lowers Intellect of target by N for 30 sec." (Brain Damage 24388; the damage is effect 1, scaled by the item's
// level; the target's Intellect does not change a damage sim). The item's bonus data lists 24388 as a historical
// chance-on-hit effect, so it only runs because item.cpp is_restored_chance_on_hit lists it. RATE: 0.4 PPM (the author, 30 Oct
// 2026; the only published figure, an emulator's own code - no log or wowsims entry), on its own hand's landed melee hits,
// as chance_on_hit sets it, scaled by its weapon speed (1.8 sec: 1.2% a hit).
void item::lobotomizer( special_effect_t& effect )
{
  effect.name_str     = "brain_damage";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  const weapon_t* w   = effect.item ? effect.item->weapon() : nullptr;
  effect.proc_chance_ = chance_on_hit_from_ppm( 0.4, ( w && w->swing_time > timespan_t::zero() )
                                                        ? w->swing_time.total_seconds() : 1.8 );
  effect.ppm_         = 0;

  if ( effect.player->find_action( effect.name_str ) )
    return;

  effect.execute_action = create_proc_action<generic_proc_t>( effect.name_str, effect, effect.driver() );
  chance_on_hit( effect );
}

// BracketSim: Hand of Justice (11815), 1 November 2026 (the author: "fix all"). "Chance on melee hit to gain 1 extra attack" (15600;
// the client gives 100% behind a 2 second cooldown, which no source agrees with). RATE: the lower of wowsims' two - classic
// 2% a landed melee hit, tbc 1.333% (the author: "take the lower number") - behind the same 2 seconds. The extra attack is the
// character's own main-hand swing, run once without starting a second swing timer, so it hits like any swing.
struct hand_of_justice_cb_t final : public dbc_proc_callback_t
{
  hand_of_justice_cb_t( const special_effect_t& e ) : dbc_proc_callback_t( e.player, e ) {}

  void execute( const spell_data_t*, player_t* target, action_state_t* state ) override
  {
    attack_t* mh = listener->main_hand_attack;
    if ( !mh )
      return;
    player_t* t = state && state->target ? state->target : target;
    const bool rep = mh->repeating;
    mh->repeating = false;
    mh->execute_on_target( t );
    mh->repeating = rep;
  }
};

static void hand_of_justice( special_effect_t& effect )
{
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  effect.proc_chance_ = 0.013333;
  effect.cooldown_    = 2_s;
  effect.ppm_         = 0;
  new hand_of_justice_cb_t( effect );
}

// BracketSim: Linken's Boomerang (11905), 1 November 2026. Its use (15712: damage, then a chance to stun or disarm - neither
// matters to a damage sim) built nothing, so the trinket's use action had nothing to fire. The damage is the spell's own.
static void linkens_boomerang( special_effect_t& effect )
{
  effect.execute_action = create_proc_action<generic_proc_t>( "linkens_boomerang", effect, "linkens_boomerang", effect.driver() );
}

// BracketSim: Pulse Seeker's Oculus (274495), 1 November 2026 (the author: "fix all"). "Your Mastery is increased by $s2, plus an
// additional $s1 while a party member is below $s5% health" (1294326). Nothing was built. The always-on $s2 (effect 2,
// scaled by the item's level) is up the whole fight; the low-health extra needs a party below 65% and is left out.
static void pulse_seekers_oculus( special_effect_t& effect )
{
  if ( buff_t::find( effect.player, "pulse_seekers_oculus" ) )
    return;
  auto b = make_buff<stat_buff_t>( effect.player, "pulse_seekers_oculus", effect.driver(), effect.item );
  b->stats.clear();
  b->add_stat( STAT_MASTERY_RATING, effect.driver()->effectN( 2 ).average( effect.item ) );
  b->set_duration( 0_ms );
  effect.player->register_combat_begin( [ b ]( player_t* ) { b->trigger(); } );
}

// BracketSim: Manipulator's Talisman (86529), 1 November 2026 (the author: "fix all"). "Your pet's attacks have a chance to deal
// an additional 50% damage as Nature, but no more than $s1" (Manipulator's Wrath 128853: 10%, the cap scaled by the item's
// level). A callback on each of the owner's pets; the extra hit is the owner's, at a flat amount (its own modifiers off).
struct manipulators_wrath_cb_t final : public dbc_proc_callback_t
{
  action_t* dmg;
  double cap;
  manipulators_wrath_cb_t( player_t* pet, const special_effect_t& e, action_t* d, double c )
    : dbc_proc_callback_t( pet, e ), dmg( d ), cap( c ) {}

  void execute( const spell_data_t*, player_t*, action_state_t* s ) override
  {
    if ( !s || !s->target || s->result_amount <= 0 )
      return;
    double amount = std::min( 0.5 * s->result_amount, cap );
    dmg->base_dd_min = dmg->base_dd_max = amount;
    dmg->execute_on_target( s->target );
  }
};

struct manipulators_wrath_t final : public spell_t
{
  manipulators_wrath_t( player_t* p, const spell_data_t* s ) : spell_t( "manipulators_wrath", p, s )
  {
    background = true;
    may_crit = may_miss = callbacks = false;
    school = SCHOOL_NATURE;
  }
  double composite_da_multiplier( const action_state_t* ) const override { return 1.0; }
  double composite_versatility( const action_state_t* ) const override { return 0.0; }
};

static void manipulators_talisman( special_effect_t& effect )
{
  const double cap = effect.driver()->effectN( 1 ).average( effect.item );
  action_t* dmg    = effect.player->find_action( "manipulators_wrath" );
  if ( !dmg )
    dmg = new manipulators_wrath_t( effect.player, effect.driver() );
  effect.player->sim->print_debug( "{} manipulators_talisman: {} pets, cap {}", *effect.player, effect.player->pet_list.size(), cap );
  for ( pet_t* pet : effect.player->pet_list )
  {
    auto pe          = new special_effect_t( pet );
    pe->name_str     = "manipulators_wrath_proc";
    pe->type         = SPECIAL_EFFECT_EQUIP;
    pe->source       = SPECIAL_EFFECT_SOURCE_ITEM;
    pe->spell_id     = effect.spell_id;
    pe->proc_flags_  = PF_MELEE | PF_MELEE_ABILITY | PF_RANGED | PF_RANGED_ABILITY | PF_MAGIC_SPELL;
    pe->proc_flags2_ = PF2_ALL_HIT;
    pe->proc_chance_ = effect.driver()->proc_chance();
    pet->special_effects.push_back( pe );
    // The pet finished its own effect setup before its owner's items ran, so its callbacks are already switched on.
    auto cb = new manipulators_wrath_cb_t( pet, *pe, dmg, cap );
    cb->initialize();
  }
}

// BracketSim: the Shattered Sun pendants (34677-34680, Shattered Sun Offensive exalted), 1 November 2026. "Your attacks /
// spells have a chance to call on the power of the Arcane if you're exalted with the Scryers, or the Light if you're
// exalted with the Aldor." Upstream registered one fixed version each; bracketsim_shattered_sun=aldor|scryer picks one,
// unset keeps upstream's. Proc chance and cooldown are the driver's (15%, 45 sec). A damage trigger is cast at the target.
//   Acumen 45481: Light's Wrath 45479 (Intellect) / Arcane Bolt 45429      Might 45482: Light's Strength 45480 / Arcane Strike 45428
//   Resolve 45483: Light's Ward 45432 (dodge) / Arcane Insight 45431      Restoration 45484: Light's Salvation 45478 / Arcane Surge 45430
static void shattered_sun_pendant( special_effect_t& effect )
{
  unsigned aldor = 0, scryer = 0;
  bool aldor_default = true;
  switch ( effect.spell_id )
  {
    case 45481: aldor = 45479; scryer = 45429; break;
    case 45482: aldor = 45480; scryer = 45428; break;
    case 45483: aldor = 45432; scryer = 45431; aldor_default = false; break;
    case 45484: aldor = 45478; scryer = 45430; break;
    default: return;
  }
  const std::string& rep = effect.player->bracketsim.shattered_sun;
  const bool use_aldor   = util::str_compare_ci( rep, "aldor" ) ? true : util::str_compare_ci( rep, "scryer" ) ? false : aldor_default;
  effect.trigger_spell_id = use_aldor ? aldor : scryer;
  effect.proc_flags2_     = PF2_ALL_HIT;  // as upstream's "ProcOn/hit": landed hits only
  const spell_data_t* trig = effect.player->find_spell( effect.trigger_spell_id );
  if ( trig->ok() && trig->effectN( 1 ).type() == E_SCHOOL_DAMAGE )
  {
    effect.execute_action = create_proc_action<generic_proc_t>( util::tokenize_fn( trig->name_cstr() ), effect,
                                                                util::tokenize_fn( trig->name_cstr() ), trig );
  }
  new dbc_proc_callback_t( effect.player, effect );
}

// BracketSim (1 Nov 2026): the Legion artifact quest copies of Ashbringer (137582) and Truthguard (137661) still carry their
// artifact's use - Wake of Ashes (209122), Eye of Tyr (209202) - which left the game with artifact weapons. Wake of Ashes
// fired at 0 seconds with no cooldown and no damage forever ("Simulator likely stuck"). The uses are not built.
static void removed_artifact_use( special_effect_t& effect )
{
  effect.type = SPECIAL_EFFECT_NONE;
}

// BracketSim: Headmaster's Charge (13937, Darkmaster Gandling, Scholomance), 1 November 2026 (the author: "gives main stat to
// party members"). "Use: Gives $M1 additional intellect to party members within $a1 yards" (18264: a 15 minute party
// aura, Intellect scaled by the item's level; the item's use has a 10 minute cooldown). Upstream builds nothing from a party
// aura. Fifteen minutes outlasts any fight and it is used before the pull, so the wearer has it from the first second.
// THE PARTY (1 Nov 2026, the author: "would give the other players the buff"): in a sim with other players (an Augmentation
// group's allies) up to 4 of them get the same Intellect - a 5-player party, damage dealers before tanks, in the order
// they were written. A raid larger than a party leaves the rest out, so the item is never credited to more than its
// party. Their buff is "headmasters_charge_party" in their own report.
void item::headmasters_charge( special_effect_t& effect )
{
  if ( !buff_t::find( effect.player, "headmasters_charge" ) )
  {
    const double amount = effect.driver()->effectN( 1 ).average( effect.item );
    auto make = [ & ]( player_t* p, util::string_view name ) {
      auto b = make_buff<stat_buff_t>( p, name, effect.driver(), effect.item );
      b->stats.clear();
      b->add_stat( STAT_INTELLECT, amount );
      b->set_duration( effect.driver()->duration() );
      return b;
    };
    buff_t* own = make( effect.player, "headmasters_charge" );
    std::vector<buff_t*> others;
    for ( player_t* p : effect.player->sim->player_list )
    {
      if ( p == effect.player || p->is_pet() || p->is_enemy() )
        continue;
      others.push_back( buff_t::find( p, "headmasters_charge_party" ) ? buff_t::find( p, "headmasters_charge_party" )
                                                                     : make( p, "headmasters_charge_party" ) );
    }
    effect.player->register_combat_begin( [ own, others ]( player_t* ) {
      own->trigger();
      int given = 0;
      for ( int pass = 0; pass < 2 && given < 4; pass++ )  // damage dealers first, then tanks
        for ( buff_t* b : others )
          if ( given < 4 && ( ( b->player->primary_role() == ROLE_TANK ) == ( pass == 1 ) ) )
          {
            b->trigger();
            given++;
          }
    } );
  }
  effect.type = SPECIAL_EFFECT_NONE;  // no use action: it is already up
}

// BracketSim: World Breaker (30090), 23 September 2026. Driver 36111: "Increases
// the critical strike of your next attack made within 4 seconds by 900" - a bonus
// the NEXT melee attack spends. RATE AND LOGIC: wowsims/tbc
// sim/common/melee_items.go - `procChance = 3.7 / 60.0` rolled on every landed
// melee hit (a flat chance, not scaled by weapon speed), and every landed melee
// hit first drops the bonus, then may grant a fresh one. This callback runs on
// every landed melee hit and does exactly that; the bonus it grants is read from
// the driver by stat_buff_t.
struct world_breaker_cb_t : public dbc_proc_callback_t
{
  double chance;

  world_breaker_cb_t( const special_effect_t& e, double c ) : dbc_proc_callback_t( e.item, e ), chance( c )
  {
  }

  void execute( const spell_data_t*, player_t*, action_state_t* ) override
  {
    proc_buff->expire();
    if ( rng().roll( chance ) )
      proc_buff->trigger();
  }
};

// BracketSim (14 Oct 2026): sixteen more CHANCE_ON_HIT weapons the Loot Finder offers. Their ItemEffect is the old
// chance-on-hit type, so upstream never built them (see is_restored_chance_on_hit in item.cpp) - they equipped and did
// nothing. The proc spells are all in this client with item-level scaling, so the AMOUNTS are the game's; the RATES are
// wowsims', cited per item, as for Chillpike and The Untamed Blade (help page: a rate is taken from wowsims when the game
// data lacks it, never made up). Revenger and Shard of Azzinoth have no rate anywhere and stay unmodelled.
//   wowsims/classic sim/common/item_effects.go: Gutgore Ripper 1.0, Deathbringer 1.0, Shadowstrike 2.2, Eskhandar's Left
//     Claw 1.0, Perdition's Blade 2.8, Drake Talon Cleaver 1.0, Kalimdor's Revenge 1.25 PPM. The 3.2 Onyxia remakes
//     (Rusted/Tarnished Gutgore Ripper, Empowered/Raging Deathbringer, Reclaimed/Reinforced Shadowstrike) are the same
//     weapons with their own spell ids and get the originals' rates.
//   wowsims/tbc sim/common/melee_items.go: Glaive of the Pit 3.7/60 a hit, The Bladefist 2.7/60 a hit, Rod of the Sun
//     King 2.7/60 a hit (10 Energy or 5 Rage), Syphon of the Nathrezim 1.0 PPM (6 sec of melee hits that drain).
static void legacy_coh_spell( special_effect_t& effect, const std::string& name, double ppm, double fallback_speed,
                              double chance_per_hit = 0 )
{
  effect.name_str     = name;
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  const weapon_t* w   = effect.item ? effect.item->weapon() : nullptr;
  const double speed  = ( w && w->swing_time > timespan_t::zero() ) ? w->swing_time.total_seconds() : fallback_speed;
  effect.proc_chance_ = chance_per_hit > 0 ? chance_per_hit : chance_on_hit_from_ppm( ppm, speed );
  effect.ppm_         = 0;

  action_t* a = effect.player->find_action( effect.name_str );
  if ( !a )
    a = create_proc_action<generic_proc_t>( effect.name_str, effect, effect.driver() );
  effect.execute_action = a;
  chance_on_hit( effect );
}

// Its second effect lowers the TARGET's stats; the generic builder hung it on the wearer as a -All-stats buff
// (2,955 -> 2,932 on a level 30 Fury), so no buff - the bolt is the whole effect for a damage sim.
static void gutgore_ripper( special_effect_t& e )     { e.disable_buff(); legacy_coh_spell( e, "gutgore_ripper", 1.0, 1.8 ); }
static void deathbringer_bolt( special_effect_t& e )  { legacy_coh_spell( e, "deathbringer_shadow_bolt", 1.0, 2.5 ); }
static void shadowstrike_drain( special_effect_t& e ) { legacy_coh_spell( e, "shadowstrike_drain_life", 2.2, 3.6 ); }
static void eskhandars_rake( special_effect_t& e )    { legacy_coh_spell( e, "eskhandars_rake", 1.0, 2.6 ); }
static void perditions_blade( special_effect_t& e )   { legacy_coh_spell( e, "perditions_blade_firebolt", 2.8, 1.8 ); }
static void drake_talon_cleaver( special_effect_t& e ){ legacy_coh_spell( e, "fatal_wound", 1.0, 3.4 ); }
static void kalimdors_revenge( special_effect_t& e )  { legacy_coh_spell( e, "kalimdors_revenge_shock", 1.25, 3.6 ); }
static void glaive_of_the_pit( special_effect_t& e )  { legacy_coh_spell( e, "glaive_of_the_pit_drain_life", 0, 3.7, 3.7 / 60.0 ); }

/*
 * BracketSim (31 Oct 2026, the author: "for the 90 with no published rate just find the proc rate from wowsims ... I can always
 * update them in the future with combat logs"). Forty-one more old CHANCE_ON_HIT weapons, NOT in the Loot Finder, so a
 * player wearing one can sim it. The proc spells are this client's own (amounts scale with the item's level); the RATES
 * are wowsims', cited per row (test-results/coh-census/wowsims-blocks.json). Where Season of Discovery and the original
 * game differ, the original's (wowsims/classic or /tbc) is used. Rates are per landed hit of the weapon's own hand, as
 * chance_on_hit_cb_t rolls every legacy weapon. Keyed by ITEM, because a driver can be shared: Winter's Bite uses
 * Hammer of the Northern Wind's Frost Bolt, Gurubashi Slicer/Crusher and Teebu's Scorching Straight Sword the Zul'Gurub
 * and Teebu's spells - wowsims has no rate for those, so on them this initializer builds nothing (as before).
 * LEGACY_COH_1101 (1 Nov 2026, the author: "do all 83 and if the data disagrees take the lower number so at worse we undervalue
 * it and not overvalue it"): fifty more, and every row now carries the LOWEST rate any source gives, compared as PPM at
 * the weapon's own speed - wowsims (classic, tbc, Season of Discovery), the AzerothCore and CMaNGOS emulator item tables
 * (spellppmRate; they disagree with wowsims and each other), and the author's logs (Ragehammer 0.12, Killmaim 0.56, Searing Blade
 * 0.06 PPM: procs per landed hit x 60 / speed). A remake takes its original's sources. Each row names the source used and
 * the others (test-results/coh-census/picked-rates.json). Flesh Piercer, Kang the Decapitator and Dustbringer have no rate.
 * Iron Knuckles is left out: its Pummel proc cost a level 30 Fury 1.4% (3,000 iterations) for 0.006% of damage.
 * Not here, with the reason: Warp Slicer / Devastation (wowsims rolls 50% a hit - always up, not a rate), Sword of Zeal
 * and Ravager (a flat damage bonus and a 9 second self-channel, no builder), Bashguuder / Rivenspike (Puncture Armor 17315:
 * armor debuffs here use log-measured flat amounts, none for this spell).
 */
struct legacy_coh_row_t
{
  unsigned item;
  const char* name;
  double ppm;       // per minute, scaled by the weapon's speed
  double per_hit;   // or a flat chance per landed hit (wowsims tbc's N/60)
  bool stat;        // a buff on the wearer (stat_buff_t from the driver), else the driver is cast at the target
};

static constexpr legacy_coh_row_t LEGACY_COH_1031[] = {
  {   9425, "pendulum_of_doom",                    0.5, 0       , false }, // wowsims classic (also: AzerothCore 1)
  {   1982, "nightblade",                          0.8, 0       , false }, // AzerothCore (also: wowsims classic 1)
  {   2164, "gut_ripper",                            1, 0       , false }, // wowsims classic (also: AzerothCore 1.8)
  {  13983, "gravestone_war_axe",                  0.5, 0       , false }, // wowsims classic (also: AzerothCore 0.6)
  {  14531, "frightskull_shaft",                   0.5, 0       , false }, // wowsims classic (also: AzerothCore 2)
  {  14541, "barovian_family_sword",               0.5, 0       , false }, // wowsims classic (also: AzerothCore 1)
  {  14576, "ebon_hilt_of_marduk",                   1, 0       , false }, // wowsims classic (also: AzerothCore 1; CMaNGOS 1)
  {    754, "shortsword_of_vengeance",               1, 0       , false }, // wowsims classic (also: AzerothCore 2)
  {   9511, "bloodletter_scalpel",                   1, 0       , false }, // wowsims classic (also: AzerothCore 1.5)
  {  13035, "serpent_slicer",                        1, 0       , false }, // wowsims classic (also: AzerothCore 1.5)
  {    809, "bloodrazor",                            1, 0       , false }, // wowsims classic (also: AzerothCore 1.5)
  {  17054, "joonhos_mercy",                         1, 0       , false }, // wowsims classic (also: AzerothCore 1.4)
  {    810, "hammer_of_the_northern_wind",         1.5, 0       , false }, // AzerothCore (also: wowsims classic 3.5)
  {   2163, "shadowblade",                           1, 0       , false }, // wowsims classic (also: AzerothCore 2)
  {   8190, "hanzo_sword",                           1, 0       , false }, // wowsims classic (also: AzerothCore 2)
  {  11603, "vilerend_slicer",                       1, 0       , false }, // wowsims classic (also: AzerothCore 2)
  {  12531, "searing_needle",                        1, 0       , false }, // wowsims classic (also: AzerothCore 2)
  {  12777, "blazing_rapier",                        1, 0       , false }, // wowsims classic (also: AzerothCore 1.7)
  {  12792, "volcanic_hammer",                       1, 0       , false }, // wowsims classic (also: AzerothCore 2)
  {  12795, "blood_talon",                           1, 0       , false }, // wowsims classic
  {  13060, "the_needler",                         1.7, 0       , false }, // AzerothCore (also: wowsims classic 3)
  {  18671, "baron_charrs_sceptre",                  1, 0       , false }, // wowsims classic (also: AzerothCore 2)
  {  12794, "masterwork_stormhammer",              0.5, 0       , false }, // wowsims classic (also: AzerothCore 2)
  {  14555, "alcors_sunrazor",                       1, 0       , false }, // wowsims classic (also: AzerothCore 3; CMaNGOS 1)
  {  17223, "thunderstrike_weapon",                  1, 0       , false }, // CMaNGOS (also: wowsims classic 1.5; AzerothCore 2)
  {   1728, "teebus_blazing_longsword",              1, 0       , false }, // wowsims classic (also: AzerothCore 1.4; CMaNGOS 1)
  {  19099, "glacial_blade",                         1, 0       , false }, // CMaNGOS (also: wowsims classic 1.4; AzerothCore 1.8)
  {  19100, "electrified_dagger",                  1.4, 0       , false }, // wowsims classic (also: AzerothCore 2)
  {  19901, "zulian_slicer",                         1, 0       , false }, // CMaNGOS (also: wowsims classic 1.2; AzerothCore 1.2)
  {  19918, "jekliks_crusher",                     1.5, 0       , false }, // wowsims sod (also: wowsims classic 4; AzerothCore 3; CMaNGOS 4)
  {  20578, "emerald_dragonfang",                    1, 0       , false }, // wowsims classic (also: AzerothCore 2.3; CMaNGOS 1)
  {  22691, "corrupted_ashbringer",                1.6, 0       , false }, // wowsims classic (also: wowsims sod 2)
  {  21856, "neretzek_drain_life",                 0.8, 0       , false }, // wowsims sod (also: AzerothCore 1.3; CMaNGOS 1)
  {  31193, "blade_of_unquenched_thirst",            0, 0.02    , false }, // wowsims tbc (also: AzerothCore 1)
  {  17112, "empyrean_demolisher",                 0.6, 0       , true  }, // wowsims sod (also: wowsims classic 1; wowsims tbc 1.077; AzerothCore 1.5; CMaNGOS 1)
  {  12790, "arcanite_champion",                     1, 0       , true  }, // wowsims classic (also: AzerothCore 1.2)
  {  23541, "khorium_champion",                      0, 0.0275  , true  }, // wowsims tbc (also: AzerothCore 1)
  {  28429, "lionheart_champion",                    0, 0.06    , true  }, // wowsims tbc
  {  28430, "lionheart_executioner",                 0, 0.06    , true  }, // wowsims tbc
  {  28439, "dragonstrike",                          0, 0.045   , true  }, // wowsims tbc (also: AzerothCore 1.5)
  {  10626, "ragehammer",                         0.12, 0       , true  }, // log: Feral, 27 procs / 3,629 hits (also: wowsims classic 1; AzerothCore 2)
  {   5815, "glacial_stone",                         2, 0       , false }, // AzerothCore
  {  28164, "tranquillien_flamberge",              0.8, 0       , false }, // AzerothCore
  {    899, "venom_web_fang",                        2, 0       , false }, // AzerothCore
  {   1387, "ghoulfang",                             1, 0       , false }, // AzerothCore
  {   5182, "shiver_blade",                        0.8, 0       , false }, // AzerothCore
  {   2205, "duskbringer",                         0.8, 0       , false }, // AzerothCore
  {   3194, "black_malice",                          2, 0       , false }, // AzerothCore
  {   5426, "serpents_kiss",                         1, 0       , false }, // AzerothCore
  {   1318, "night_reaver",                          1, 0       , false }, // AzerothCore
  {   1482, "shadowfang",                          1.6, 0       , false }, // AzerothCore
  {   2256, "skeletal_club",                      0.75, 0       , false }, // AzerothCore
  {  12992, "searing_blade",                      0.06, 0       , false }, // log: Survival, 5 procs / 1,390 hits (also: AzerothCore 1; log: Arms, 9 procs / 133 hits 1.13)
  {   4446, "blackvenom_blade",                      2, 0       , false }, // AzerothCore
  {   4449, "naraxis_fang",                          2, 0       , false }, // AzerothCore
  {   5752, "wyvern_tailspike",                    1.5, 0       , false }, // AzerothCore
  {  13016, "killmaim",                           0.56, 0       , false }, // log: Fury, 257 procs / 7,675 hits (also: AzerothCore 0.8)
  {  13032, "sword_of_corruption",                 1.4, 0       , false }, // AzerothCore (also: CMaNGOS 1.4)
  {   9486, "supercharger_battle_axe",             0.9, 0       , false }, // AzerothCore
  {  13057, "bloodpike",                           1.5, 0       , false }, // AzerothCore
  {   2299, "burning_war_axe",                       1, 0       , false }, // AzerothCore
  {   7753, "bloodspiller",                        0.9, 0       , false }, // AzerothCore
  {  12974, "the_black_knight",                   1.35, 0       , false }, // AzerothCore
  {   1726, "poison_tipped_bone_spear",            1.5, 0       , false }, // AzerothCore
  {   7730, "cobalt_crusher",                    1.875, 0       , false }, // AzerothCore
  {   8225, "tainted_pierce",                        1, 0       , false }, // CMaNGOS (also: AzerothCore 2)
  {  12250, "midnight_axe",                        1.1, 0       , false }, // AzerothCore
  {   1265, "scorpion_sting",                      1.3, 0       , false }, // AzerothCore
  {   5756, "sliverblade",                         1.7, 0       , false }, // AzerothCore
  {  17704, "edge_of_winter",                        1, 0       , false }, // AzerothCore
  {   3854, "frost_tiger_blade",                   0.8, 0       , false }, // AzerothCore
  {   9386, "excavators_brand",                      1, 0       , false }, // AzerothCore
  {  13054, "grim_reaper",                           1, 0       , false }, // AzerothCore
  {  13051, "witchfury",                           1.2, 0       , false }, // AzerothCore
  {   2915, "taran_icebreaker",                      2, 0       , false }, // AzerothCore
  {   7959, "blight",                                2, 0       , false }, // AzerothCore
  {  10623, "winters_bite",                          1, 0       , false }, // AzerothCore
  {  10628, "deathblow_weapon",                    1.2, 0       , false }, // AzerothCore
  {    811, "axe_of_the_deep_woods",               0.8, 0       , false }, // CMaNGOS (also: AzerothCore 1.35)
  {   1263, "brain_hacker",                          1, 0       , false }, // CMaNGOS
  {  12621, "demonfork",                           1.4, 0       , false }, // AzerothCore
  {  13285, "the_blackrock_slicer",                0.8, 0       , false }, // AzerothCore (also: CMaNGOS 1)
  {  19852, "ancient_hakkari_manslayer",             1, 0       , false }, // CMaNGOS (also: AzerothCore 2)
  {  19908, "sceptre_of_smiting",                    1, 0       , false }, // CMaNGOS (also: AzerothCore 1.5)
  {  19910, "arlokks_grasp",                         1, 0       , false }, // CMaNGOS (also: AzerothCore 3.5)
  { 203801, "gurubashi_slicer",                      1, 0       , false }, // CMaNGOS (as Zulian Slicer) (also: wowsims classic (as Zulian Slicer) 1.2; AzerothCore (as Zulian Slicer) 1.2)
  { 203804, "sceptre_of_hexing",                     1, 0       , false }, // CMaNGOS (as Sceptre of Smiting) (also: AzerothCore (as Sceptre of Smiting) 1.5)
  { 203805, "gurubashis_grasp",                      1, 0       , false }, // CMaNGOS (as Arlokk's Grasp) (also: AzerothCore (as Arlokk's Grasp) 3.5)
  { 203806, "gurubashi_crusher",                   1.5, 0       , false }, // wowsims sod (as Jeklik's Crusher) (also: wowsims classic (as Jeklik's Crusher) 4; AzerothCore (as Jeklik's Crusher) 3; CMaNGOS (as Jeklik's Crusher) 4)
  { 159840, "teebus_scorching_straight_sword",       1, 0       , false }, // wowsims classic (as Teebu's Blazing Longsword) (also: AzerothCore (as Teebu's Blazing Longsword) 1.4; CMaNGOS (as Teebu's Blazing Longsword) 1)
  {  49301, "reclaimed_thunderstrike",               1, 0       , false }, // CMaNGOS (as Thunderstrike) (also: wowsims classic (as Thunderstrike) 1.5; AzerothCore (as Thunderstrike) 2)
  {  49497, "reinforced_thunderstrike",              1, 0       , false }, // 5 Nov 2026: the heroic remake, driver 21179 - Reclaimed's sources (as Thunderstrike)
};

static void legacy_coh_1031( special_effect_t& effect )
{
  const unsigned id = effect.item ? effect.item->parsed.data.id : 0;
  for ( const auto& row : LEGACY_COH_1031 )
  {
    if ( row.item != id )
      continue;
    if ( row.stat )
      weapon_stat_proc( effect, row.name, row.ppm, 2.6, false, row.per_hit );
    else
    {
      // The spell is cast at the target; a second effect that lowers the TARGET's stats (Frightskull Shaft's Strength) is
      // no buff for the wearer - the generic builder hung it on the wearer (-2.8% on a level 30 Fury), as Gutgore Ripper's.
      effect.disable_buff();
      legacy_coh_spell( effect, row.name, row.ppm, 2.6, row.per_hit );
    }
    return;
  }
  effect.type = SPECIAL_EFFECT_NONE;  // another item on a shared driver: no published rate, so nothing (as before)
}

static void the_bladefist( special_effect_t& effect )
{
  effect.name_str     = "the_bladefist";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  /*
   * 6.6% A MAIN-HAND HIT (2 Nov 2026, fitted from a log; was 2.7 / 60 = 4.5%). A Fury Warrior with it in the main hand,
   * one report: 325 procs from ~4,934 main-hand hits (6.4-6.9% by maximum likelihood). Own-hand only, as before: within
   * 1.5 ms of a proc, 8 sit on main-hand-only hits and 2 on off-hand-only, with the two hands landing ~equal hits.
   */
  effect.proc_chance_ = 0.066;
  effect.ppm_         = 0;
  /*
   * NO 45 SEC COOLDOWN (1 Nov 2026, the author: the cooldown is the Timewalking version's only). The 45 sec is the haste
   * buff's own proc cooldown (35131's aura options): it limits what that buff procs, not how often the weapon applies
   * it. The Timewalking Bladefist (124030) carries its 45 sec on its own driver, 196446 (15%, 45s cooldown). With no
   * cooldown set here, special_effect_t::cooldown() fell back to 35131's and held the proc for 45 sec.
   */
  effect.cooldown_    = timespan_t::zero();
  if ( !already_built( effect ) )
  {
    auto buff = make_buff<stat_buff_t>( effect.player, effect.name_str, effect.driver(), effect.item );
    buff->set_chance( 1.0 );
    effect.custom_buff = buff;
  }
  chance_on_hit( effect );
}

struct sun_king_cb_t : public chance_on_hit_cb_t
{
  gain_t* gain;
  sun_king_cb_t( const special_effect_t& e ) : chance_on_hit_cb_t( e ), gain( e.player->get_gain( "rod_of_the_sun_king" ) ) {}
  void execute( const spell_data_t*, player_t*, action_state_t* ) override
  {
    if ( listener->primary_resource() == RESOURCE_ENERGY )
      listener->resource_gain( RESOURCE_ENERGY, 10, gain );
    else if ( listener->primary_resource() == RESOURCE_RAGE )
      listener->resource_gain( RESOURCE_RAGE, 5, gain );
  }
};

static void rod_of_the_sun_king( special_effect_t& effect )
{
  // Rage and Energy users only (wowsims: HasRageBar / HasEnergyBar); anyone else wears a stat stick.
  const resource_e r = effect.player->primary_resource();
  if ( r != RESOURCE_ENERGY && r != RESOURCE_RAGE )
    return;
  effect.name_str     = "rod_of_the_sun_king";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY | PF_MAGIC_SPELL;
  effect.proc_flags2_ = PF2_ALL_HIT;
  effect.proc_chance_ = 2.7 / 60.0;
  effect.ppm_         = 0;
  effect.weapon_proc  = false;
  effect.disable_action();
  effect.disable_buff();
  new sun_king_cb_t( effect );
}

struct siphon_drain_cb_t : public dbc_proc_callback_t
{
  buff_t* buff;
  action_t* drain;
  siphon_drain_cb_t( const special_effect_t& e, buff_t* b, action_t* a ) : dbc_proc_callback_t( e.player, e ), buff( b ), drain( a ) {}
  void execute( const spell_data_t*, player_t*, action_state_t* s ) override
  {
    if ( buff->check() && s && s->target )
      drain->execute_on_target( s->target );
  }
};

static void syphon_of_the_nathrezim( special_effect_t& effect )
{
  effect.name_str     = "siphon_essence";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  const weapon_t* w   = effect.item ? effect.item->weapon() : nullptr;
  effect.proc_chance_ = chance_on_hit_from_ppm( 1.0, ( w && w->swing_time > timespan_t::zero() ) ? w->swing_time.total_seconds() : 2.6 );
  effect.ppm_         = 0;
  if ( already_built( effect ) )
  {
    chance_on_hit( effect );
    return;
  }
  auto buff = make_buff( effect.player, effect.name_str, effect.driver(), effect.item );
  buff->set_chance( 1.0 );
  effect.custom_buff = buff;
  effect.disable_action();
  chance_on_hit( effect );

  // While Siphon Essence is up, every landed melee hit drains (40293).
  auto drain_effect          = new special_effect_t( effect.player );
  drain_effect->name_str     = "siphon_essence_drain";
  drain_effect->item         = effect.item;
  drain_effect->proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  drain_effect->proc_flags2_ = PF2_ALL_HIT;
  drain_effect->proc_chance_ = 1.0;
  drain_effect->ppm_         = 0;
  drain_effect->disable_action();
  drain_effect->disable_buff();
  effect.player->special_effects.push_back( drain_effect );
  action_t* drain = create_proc_action<generic_proc_t>( "siphon_essence_drain", *drain_effect, effect.player->find_spell( 40293 ) );
  new siphon_drain_cb_t( *drain_effect, buff, drain );
}

// BracketSim (14 Oct 2026): Ampoule of Pure Void (151312), "Use: Void energy pools at your feet for 10 sec, dealing
// (N * 10) Shadow damage to targets standing within the area. You are healed for 300% of the damage dealt. (90 sec)".
// The use driver (250765) only makes an area trigger, so nothing ever hit. The pool's damage is Pool of Pure Void
// (250766): its first effect per tick, ten ticks (its second effect, and the tooltip's *10), one a second, everything
// within 5 yards - a target dummy stands in it. Item-level scaling from the game data; the healing is not damage.
struct pool_of_pure_void_t : public generic_proc_t
{
  pool_of_pure_void_t( const special_effect_t& e ) : generic_proc_t( e, "pool_of_pure_void", e.player->find_spell( 250766 ) )
  {
    const auto& eff = data().effectN( 1 );
    base_td        = eff.average( e.item );
    base_dd_min = base_dd_max = 0;
    dot_duration   = timespan_t::from_seconds( data().effectN( 2 ).base_value() );
    base_tick_time = 1_s;
    hasted_ticks   = false;
    tick_may_crit  = true;
    aoe            = -1;
    radius         = eff.radius_max();
    school         = SCHOOL_SHADOW;
  }
};

static void ampoule_of_pure_void( special_effect_t& effect )
{
  effect.type = SPECIAL_EFFECT_USE;  // a custom handler leaves it _CUSTOM, which use_item cannot find
  action_t* a = effect.player->find_action( "pool_of_pure_void" );
  if ( !a )
    a = create_proc_action<pool_of_pure_void_t>( "pool_of_pure_void", effect );
  effect.execute_action = a;
}

// BracketSim (15 Oct 2026): HELPERS MEASURED FROM RAID LOGS. Book of the Dead's Skeleton, Dragon's Call's Emerald Dragon
// Whelp and Vanquished Clutches of Yogg-Saron's tentacles are creatures whose damage is not in the game data, so they
// were never modelled. the author's WarcraftLogs uploads (level 30 raids, 2024-2026) record them directly: per summon the
// median number of hits, the swing interval, the mean hit (crits included) and the crit rate (scratchpad
// special/wcl/summon.mjs, summon-gaps.mjs). Each summon lands those hits on its own, so overlapping summons add up as in
// game; the hit is the logged post-mitigation amount, so no armor, and the player's own damage buffs do not apply.
// Level 30 only - the bracket the logs were recorded at.
struct log_pet_hit_t : public generic_proc_t
{
  double crit;
  log_pet_hit_t( const special_effect_t& e, util::string_view n, double noncrit, double crit_ )
    : generic_proc_t( e, n, spell_data_t::nil() ), crit( crit_ )
  {
    background = proc = true;
    callbacks = false;
    may_crit = true;
    may_miss = may_dodge = may_parry = may_block = false;
    school = SCHOOL_PHYSICAL;
    base_dd_min = base_dd_max = noncrit;
  }
  double composite_crit_chance() const override { return crit; }
  double composite_da_multiplier( const action_state_t* ) const override { return 1.0; }
  // 5 Nov 2026: and none of the player's damage multipliers or Versatility either - they were still applied, so the
  // logged hit came out 11-23% high (Book of the Dead's Skeleton 79 vs 71 logged, Emerald Dragon Whelp 81.5 vs 66).
  double composite_player_multiplier( const action_state_t* ) const override { return 1.0; }
  double composite_versatility( const action_state_t* ) const override { return 1.0; }
  double composite_persistent_multiplier( const action_state_t* ) const override { return 1.0; }
  double composite_target_multiplier( player_t* ) const override { return 1.0; }
  double composite_target_armor( const action_state_t* ) const override { return 0; }
};

struct log_pet_summon_t : public generic_proc_t
{
  action_t* hit;
  int hits;
  timespan_t swing;
  log_pet_summon_t( const special_effect_t& e, util::string_view n, action_t* h, int hits_, timespan_t swing_ )
    : generic_proc_t( e, n, spell_data_t::nil() ), hit( h ), hits( hits_ ), swing( swing_ )
  {
    background = true;
    harmful = may_miss = may_crit = callbacks = false;
    trigger_gcd = 0_ms;
  }
  void execute() override
  {
    generic_proc_t::execute();
    player_t* t = target;
    for ( int i = 1; i <= hits; i++ )
      make_event( *sim, swing * i, [ this, t ]() { if ( !t->is_sleeping() ) hit->execute_on_target( t ); } );
  }
};

// mean hit / (1 + crit) = the non-crit hit (crits double).
static action_t* log_pet( special_effect_t& e, util::string_view name, double mean, double crit, int hits, double swing )
{
  if ( action_t* a = e.player->find_action( name ) )
    return a;
  auto hit = new log_pet_hit_t( e, fmt::format( "{}_hit", name ), mean / ( 1.0 + crit ), crit );
  return new log_pet_summon_t( e, name, hit, hits, timespan_t::from_seconds( swing ) );
}

// Dragon's Call (10847): the driver's own 1.5 RPPM (haste); whelp 4 hits, 3.24 s apart, mean 66, 23.5% crit (2 wearers,
// 14 summons, 51 hits). Book of the Dead (13353): no rate in the game data - 0.51 summons a minute in the logs (6
// wearers, 30 summons), as RPPM; Skeleton 24 hits, 1.62 s apart, mean 71, 14.2% crit (670 hits). Clutches (46312): the
// use, 2 min; tentacle 7 hits, 1.91 s apart, mean 326 over its three kinds, 14.5% crit (10 wearers, 48 summons).
static void dragons_call( special_effect_t& e )
{
  if ( e.player->true_level > 30 ) { e.type = SPECIAL_EFFECT_NONE; return; }
  e.execute_action = log_pet( e, "emerald_dragon_whelp", 66, 0.235, 4, 3.24 );
  e.disable_buff();
  new dbc_proc_callback_t( e.player, e );
}

static void book_of_the_dead( special_effect_t& e )
{
  if ( e.player->true_level > 30 ) { e.type = SPECIAL_EFFECT_NONE; return; }
  e.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY | PF_RANGED | PF_RANGED_ABILITY | PF_MAGIC_SPELL | PF_NONE_HARMFUL;
  e.proc_flags2_ = PF2_ALL_HIT;
  e.ppm_         = -0.51;  // negative = real PPM
  e.rppm_scale_  = RPPM_NONE;
  e.proc_chance_ = 1.0;
  e.execute_action = log_pet( e, "summoned_skeleton", 71, 0.142, 24, 1.62 );
  e.disable_buff();
  new dbc_proc_callback_t( e.player, e );
}

static void vanquished_clutches( special_effect_t& e )
{
  if ( e.player->true_level > 30 ) { e.type = SPECIAL_EFFECT_NONE; return; }
  e.type = SPECIAL_EFFECT_USE;  // a custom handler leaves it _CUSTOM, which use_item cannot find
  e.execute_action = log_pet( e, "vanquished_tentacle", 326, 0.145, 7, 1.91 );
}

void item::world_breaker( special_effect_t& effect )
{
  effect.name_str     = "world_breaker";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  effect.proc_chance_ = 1.0;  // the callback sees every landed hit; the 3.7/60 roll is inside it
  effect.ppm_         = 0;
  effect.weapon_proc  = false;

  if ( !already_built( effect ) )
  {
    auto buff = make_buff<stat_buff_t>( effect.player, effect.name_str, effect.driver(), effect.item );
    buff->set_chance( 1.0 );
    effect.custom_buff = buff;
  }

  new world_breaker_cb_t( effect, 3.7 / 60.0 );
}

// BracketSim: Variable Pulse Lightning Capacitor (68925 normal, 69110 heroic,
// 171640), 23 September 2026. Drivers 96887 / 97119: a damaging spell or periodic
// CRIT, at most once per 2.5 sec (the driver's own internal cooldown), grants an
// Electrical Charge (96890, up to 10); then a 50% chance fires Lightning Bolt
// (96891) for the per-charge damage times the charges, which resets them.
//
// MECHANIC AND RATE: wowsims/cata sim/common/cata/damage_procs.go - OnSpellHitDealt
// and OnPeriodicDamageDealt, OutcomeCrit, ICD 2.5 s, `procChance := 0.5` from
// their video research ("p=.48"). the author, 18 September: "copy theirs for proc
// logic crits etc as that's never changed".
// AMOUNT: this client's own. Lightning Bolt 96891 carries no damage in this
// build (its School Damage effect reads 0), and the driver's effect #1 is the
// scaled per-charge value - 1,560 at the spell query's item level for 96887 -
// so that is what each charge is worth, at the trinket's own item level.
struct vplc_bolt_t : public generic_proc_t
{
  double per_charge;

  vplc_bolt_t( const special_effect_t& e )
    : generic_proc_t( e, "variable_pulse_lightning_bolt", e.player->find_spell( 96891 ) ),
      per_charge( e.driver()->effectN( 1 ).average( e.item ) )
  {
    school = SCHOOL_NATURE;
  }
};

struct vplc_cb_t : public dbc_proc_callback_t
{
  buff_t* charges;
  vplc_bolt_t* bolt;

  vplc_cb_t( const special_effect_t& e, buff_t* c, vplc_bolt_t* b ) : dbc_proc_callback_t( e.item, e ), charges( c ), bolt( b )
  {
  }

  void execute( const spell_data_t*, player_t* target, action_state_t* s ) override
  {
    charges->trigger();
    if ( rng().roll( 0.5 ) )
    {
      bolt->base_dd_min = bolt->base_dd_max = bolt->per_charge * charges->check();
      bolt->execute_on_target( target ? target : ( s && s->target ? s->target : listener->target ) );
      charges->expire();
    }
  }
};

void item::variable_pulse_lightning_capacitor( special_effect_t& effect )
{
  effect.name_str     = "variable_pulse_lightning_capacitor";
  effect.proc_flags_  = PF_MAGIC_SPELL | PF_PERIODIC;
  effect.proc_flags2_ = PF2_CRIT;
  effect.proc_chance_ = 1.0;
  effect.ppm_         = 0;

  auto charges = buff_t::find( effect.player, "electrical_charge" );
  if ( !charges )
    charges = make_buff( effect.player, "electrical_charge", effect.player->find_spell( 96890 ) )
                  ->set_max_stack( 10 )
                  ->set_duration( timespan_t::zero() );

  auto bolt = debug_cast<vplc_bolt_t*>( create_proc_action<vplc_bolt_t>( "variable_pulse_lightning_bolt", effect ) );
  new vplc_cb_t( effect, charges, bolt );
}

// BracketSim (5 Nov 2026): The Lightning Capacitor (28785), driver 37657: "You gain an Electrical Charge each time
// you cause a non-periodic damaging spell critical strike. When you reach 3 Electrical Charges, they will release,
// firing a Lightning Bolt". The driver's proc trigger is the placeholder 18350, so nothing happened. From the data:
// Magic Hostile Spell, crits only, 2.5 sec internal cooldown, 3 charges (effect #1), Lightning Bolt 37661 scaled
// by the trinket's item level. (Old SimC: "OnSpellCrit_750Nature_3Stack_2.5Cd", the same rule.)
struct lightning_capacitor_cb_t : public dbc_proc_callback_t
{
  buff_t* charges;
  action_t* bolt;
  lightning_capacitor_cb_t( const special_effect_t& e, buff_t* c, action_t* b ) :
    dbc_proc_callback_t( e.item, e ), charges( c ), bolt( b ) {}
  void execute( const spell_data_t*, player_t* target, action_state_t* s ) override
  {
    charges->trigger();
    if ( charges->at_max_stacks() )
    {
      charges->expire();
      bolt->execute_on_target( target ? target : ( s && s->target ? s->target : listener->target ) );
    }
  }
};

// Thunder Capacitor (38072, 5 Nov 2026), driver 54841, is the same device: "You gain a Thunder Charge each time you cause a
// damaging spell critical strike. When you reach N Thunder Charges, they will release, firing a Lightning Bolt" (54843),
// the same 2.5 sec internal cooldown and placeholder trigger 18350. Its charge count is its own effect #1.
static void capacitor_effect( special_effect_t& effect, const char* name, const char* charge_name, unsigned bolt_id )
{
  effect.name_str     = name;
  effect.proc_flags_  = PF_MAGIC_SPELL;
  effect.proc_flags2_ = PF2_CRIT;
  effect.proc_chance_ = 1.0;
  effect.ppm_         = 0;
  int need = std::max( 1, as<int>( effect.driver()->effectN( 1 ).base_value() ) );
  auto charges = buff_t::find( effect.player, charge_name );
  if ( !charges )
    charges = make_buff( effect.player, charge_name, spell_data_t::nil() )
                  ->set_max_stack( need )
                  ->set_duration( timespan_t::zero() );
  auto bolt = create_proc_action<generic_proc_t>( std::string( name ) + "_bolt", effect, effect.player->find_spell( bolt_id ) );
  new lightning_capacitor_cb_t( effect, charges, bolt );
}

static void the_lightning_capacitor( special_effect_t& effect )
{
  capacitor_effect( effect, "lightning_capacitor", "electrical_charge_capacitor", 37661 );
}

static void thunder_capacitor( special_effect_t& effect )
{
  capacitor_effect( effect, "thunder_capacitor", "thunder_charge", 54843 );
}

/*
 * BracketSim tempus1208 (8 Dec 2026): Capacitive Primal Diamond (gem 95346, enchant 5032). Driver 137595 "Lightning Strike
 * Charges Trigger" carries the rate (19.27 RPPM, haste, per-spec modifiers) and the flags (white and yellow melee and
 * ranged) but no trigger, so the generic builder made nothing ("No constructible buff or action") and the gem simulated
 * as its stat alone. From the data: each proc adds a Capacitance charge (137596, 5 stacks, 60 s); at 5 they release a
 * Lightning Strike (137597, Nature, AP coefficient 1.5) on the target. The driver keeps its own rate and flags.
 */
static void capacitive_primal_diamond( special_effect_t& effect )
{
  effect.name_str = "capacitive_primal_diamond";
  auto charges = buff_t::find( effect.player, "capacitance" );
  if ( !charges )
    charges = make_buff( effect.player, "capacitance", effect.player->find_spell( 137596 ) );
  auto strike = create_proc_action<generic_proc_t>( "lightning_strike_capacitive", effect, effect.player->find_spell( 137597 ) );
  new lightning_capacitor_cb_t( effect, charges, strike );
}

/*
 * BracketSim (5 Nov 2026, the author: "keep looking there's tens of thousands of items ... you can code in things that aren't
 * in our loot finder"). Items outside the Loot Finder whose driver the generic builder cannot use ("No constructible
 * buff or action"): the damage sits in the driver's own numbers, or one spell further on (a missile, an area trigger, a
 * periodic aura), or the proc is "Proc Trigger Damage" - extra damage on each hit. Each handler below takes the amount
 * from the client's data at the item's own level and the proc rate, flags and cooldown from the driver. What the data
 * cannot give (a missing-health bonus, an area trigger's movement) is left out and named, so these under-count rather
 * than over-count.
 */
struct flat_item_hit_t : public generic_proc_t
{
  flat_item_hit_t( const special_effect_t& e, util::string_view n, const spell_data_t* s, double amount, school_e sch,
                   int targets, bool split )
    : generic_proc_t( e, n, s )
  {
    base_dd_min = base_dd_max = amount;
    spell_power_mod.direct = attack_power_mod.direct = 0;
    if ( sch != SCHOOL_NONE )
      school = sch;
    aoe = targets;
    split_aoe_damage = split;
    may_crit = true;
  }
};

static action_t* flat_item_hit( special_effect_t& effect, const std::string& name, double amount, school_e school,
                                int targets = 0, bool split = false, const spell_data_t* spell = nullptr )
{
  action_t* a = effect.player->find_action( name );
  if ( !a )
    a = create_proc_action<flat_item_hit_t>( name, effect, spell ? spell : effect.driver(), amount, school, targets, split );
  return a;
}

// One flat hit each time the driver procs.
static void item_proc_hit( special_effect_t& effect, const std::string& name, double amount, school_e school,
                           int targets = 0, bool split = false )
{
  effect.name_str = name;
  effect.disable_buff();
  effect.execute_action = flat_item_hit( effect, name, amount, school, targets, split );
  new dbc_proc_callback_t( effect.player, effect );
}

// N hits, `gap` apart, each time the driver procs (a short periodic aura).
struct item_repeat_cb_t : public dbc_proc_callback_t
{
  action_t* hit;
  int count;
  timespan_t gap;
  item_repeat_cb_t( const special_effect_t& e, action_t* h, int n, timespan_t g ) : dbc_proc_callback_t( e.item, e ), hit( h ), count( n ), gap( g ) {}
  void execute( const spell_data_t*, player_t* target, action_state_t* s ) override
  {
    player_t* t = target ? target : ( s && s->target ? s->target : listener->target );
    hit->execute_on_target( t );
    for ( int i = 1; i < count; i++ )
      make_event( *listener->sim, gap * i, [ this, t ]() { if ( !t->is_sleeping() ) hit->execute_on_target( t ); } );
  }
};

static void item_proc_repeat( special_effect_t& effect, const std::string& name, double amount, school_e school, int count,
                              timespan_t gap, int targets = 0, timespan_t delay = timespan_t::zero() )
{
  effect.name_str = name;
  effect.disable_buff();
  auto hit = flat_item_hit( effect, name, amount, school, targets );
  if ( delay > timespan_t::zero() )
  {
    // Nether Conductors: one hit, `delay` after the proc.
    struct delayed_cb_t : public dbc_proc_callback_t
    {
      action_t* hit; timespan_t delay;
      delayed_cb_t( const special_effect_t& e, action_t* h, timespan_t d ) : dbc_proc_callback_t( e.item, e ), hit( h ), delay( d ) {}
      void execute( const spell_data_t*, player_t* target, action_state_t* s ) override
      {
        player_t* t = target ? target : ( s && s->target ? s->target : listener->target );
        make_event( *listener->sim, delay, [ this, t ]() { hit->execute_on_target( t->is_sleeping() ? listener->target : t ); } );
      }
    };
    new delayed_cb_t( effect, hit, delay );
    return;
  }
  new item_repeat_cb_t( effect, hit, count, gap );
}

// "Proc Trigger Damage": extra damage on each qualifying hit, optionally only while a buff is up and only for one school.
struct item_extra_hit_cb_t : public dbc_proc_callback_t
{
  action_t* hit;
  buff_t* gate;
  school_e only;
  item_extra_hit_cb_t( const special_effect_t& e, action_t* h, buff_t* g, school_e o ) :
    dbc_proc_callback_t( e.player, e ), hit( h ), gate( g ), only( o ) {}
  void execute( const spell_data_t*, player_t*, action_state_t* s ) override
  {
    if ( !s || !s->target || !s->action || s->action == hit || ( gate && !gate->check() ) )
      return;
    if ( only != SCHOOL_NONE && ( s->result_type != result_amount_type::DMG_DIRECT || !dbc::is_school( s->action->get_school(), only ) ) )
      return;
    hit->execute_on_target( s->target );
  }
};

// Nightfall weapons (Cut of the Curseblade 1224456): "Your autoattacks do an additional N Shadow damage".
static void cut_of_the_curseblade( special_effect_t& effect )
{
  effect.name_str = "cut_of_the_curseblade";
  effect.disable_buff();
  effect.disable_action();
  effect.proc_flags2_ = PF2_ALL_HIT;
  auto hit = flat_item_hit( effect, "cut_of_the_curseblade", effect.driver()->effectN( 1 ).average( effect.item ), SCHOOL_SHADOW );
  new item_extra_hit_cb_t( effect, hit, nullptr, SCHOOL_NONE );
}

// The four Tomes (172129-172132): "Your direct damage <school> spells deal an additional N <school> damage".
static void school_tome( special_effect_t& effect, const char* name, school_e school )
{
  effect.name_str = name;
  effect.disable_buff();
  effect.disable_action();
  effect.proc_flags2_ = PF2_ALL_HIT;
  auto hit = flat_item_hit( effect, name, effect.driver()->effectN( 1 ).average( effect.item ), school );
  new item_extra_hit_cb_t( effect, hit, nullptr, school );
}
static void tome_fiery_arcana( special_effect_t& e )  { school_tome( e, "fiery_arcana", SCHOOL_FIRE ); }
static void tome_ice_lord( special_effect_t& e )      { school_tome( e, "ice_lords_touch", SCHOOL_FROST ); }
static void tome_shadow_force( special_effect_t& e )  { school_tome( e, "shadow_force", SCHOOL_SHADOW ); }
static void tome_arcane( special_effect_t& e )        { school_tome( e, "touch_of_the_arcane", SCHOOL_ARCANE ); }

// Vibrant Temple Masonry 202911 / Temple Priestess' Charm 202916: Wrath of Elune (202912 / 202917) for 15 sec, during
// which each attack (Masonry) or damaging spell (Charm) inflicts N additional Holy damage - the buff's own proc flags.
static void wrath_of_elune( special_effect_t& effect )
{
  const spell_data_t* buff_spell = effect.trigger();
  const std::string name = effect.spell_id == 202916 ? "wrath_of_elune_spell" : "wrath_of_elune";
  effect.name_str = name;
  buff_t* buff = buff_t::find( effect.player, name );
  if ( !buff )
    buff = make_buff( effect.player, name, buff_spell );
  effect.custom_buff = buff;
  new dbc_proc_callback_t( effect.item, effect );

  auto* extra = new special_effect_t( effect.player );
  extra->name_str     = name + "_damage";
  extra->type         = SPECIAL_EFFECT_EQUIP;
  extra->source       = SPECIAL_EFFECT_SOURCE_ITEM;
  extra->item         = effect.item;
  extra->spell_id     = buff_spell->id();
  extra->proc_flags_  = buff_spell->proc_flags();
  extra->proc_flags2_ = PF2_ALL_HIT;
  extra->proc_chance_ = 1.0;
  extra->ppm_         = 0;
  extra->disable_action();
  extra->disable_buff();
  effect.player->special_effects.push_back( extra );
  auto hit = flat_item_hit( *extra, name + "_damage", buff_spell->effectN( 1 ).average( effect.item ), SCHOOL_HOLY );
  new item_extra_hit_cb_t( *extra, hit, buff, SCHOOL_NONE );
}

static void pocket_void_portal( special_effect_t& e )   // Vortex Bomb 224162: arcane, the target and nearby enemies
{ item_proc_hit( e, "vortex_bomb", e.player->find_spell( 224162 )->effectN( 1 ).average( e.item ), SCHOOL_ARCANE, -1 ); }
static void nether_conductors( special_effect_t& e )    // Nether Energy: 5 sec after the proc, 224155 to nearby enemies
{ item_proc_repeat( e, "nether_energy", e.player->find_spell( 224155 )->effectN( 1 ).average( e.item ), SCHOOL_ARCANE, 1,
                    timespan_t::zero(), -1, e.player->find_spell( 224154 )->duration() ); }
static void stellagosas_breath( special_effect_t& e )   // "${$202841s1*3} damage over 2 sec", a cone: 3 hits 1 sec apart
{ item_proc_repeat( e, "stellagosas_breath", e.player->find_spell( 202841 )->effectN( 1 ).average( e.item ), SCHOOL_FIRE, 3,
                    timespan_t::from_seconds( 1 ), -1 ); }
static void lightning_tether( special_effect_t& e )     // 255586 every 0.5 sec for 3 sec (its second chain target left out)
{ item_proc_repeat( e, "lightning_jolt", e.player->find_spell( 255586 )->effectN( 1 ).average( e.item ), SCHOOL_NATURE, 6,
                    timespan_t::from_seconds( 0.5 ) ); }
static void beogokas_tooth_and_claw( special_effect_t& e )  // "up to $s1*1.15" by missing health: the base $s1 only
{ item_proc_hit( e, "algetis_gaping_maw", e.driver()->effectN( 1 ).average( e.item ), SCHOOL_PHYSICAL ); }
static void versatile_storm_lure( special_effect_t& e )     // the damage half ($s2); the heal half is not simmed
{ item_proc_hit( e, "versatile_storm_lure", e.driver()->effectN( 2 ).average( e.item ), SCHOOL_NATURE ); }
static void sharp_axe_holster( special_effect_t& e )        // $s1; the bonus below 40% health is left out
{ item_proc_hit( e, "sharp_axe_holster", e.driver()->effectN( 1 ).average( e.item ), SCHOOL_PHYSICAL ); }
static void lucky_lynx_locket( special_effect_t& e )        // $s1 split between nearby enemies; the per-target bonus left out
{ item_proc_hit( e, "lucky_lynx_locket", e.driver()->effectN( 1 ).average( e.item ), SCHOOL_PHYSICAL, -1, true ); }
static void tempest_arc( special_effect_t& e )              // $s1 split between the target and up to $s2 more
{ item_proc_hit( e, "arcing_blast", e.driver()->effectN( 1 ).average( e.item ), SCHOOL_NATURE,
                 1 + as<int>( e.driver()->effectN( 2 ).base_value() ), true ); }
static void vengeful_fire_spirit( special_effect_t& e )     // ${$<rolemult>*$s1}: 0.66 for tank and healer specs
{
  const role_e r = e.player->primary_role();
  item_proc_hit( e, "vengeful_fire_spirit", e.driver()->effectN( 1 ).average( e.item ) * ( r == ROLE_TANK || r == ROLE_HEAL ? 0.66 : 1.0 ), SCHOOL_FIRE );
}
static void fetid_dartfrog_idol( special_effect_t& e )      // "a total of ${$s2*7} damage over 3 sec": one hit of it
{ item_proc_hit( e, "fetid_dartfrog_idol", e.driver()->effectN( 2 ).average( e.item ) * 7, SCHOOL_NATURE ); }
static void gruffys_dented_horn( special_effect_t& e )      // $s1 to the target (others he passes through left out)
{ item_proc_hit( e, "gruffys_charge", e.driver()->effectN( 1 ).average( e.item ), SCHOOL_PHYSICAL ); }
static void memory_of_nulltheria( special_effect_t& e )     // $s1 split between all nearby enemies
{ item_proc_hit( e, "voidtouched_horror", e.driver()->effectN( 1 ).average( e.item ), SCHOOL_SHADOW, -1, true ); }
static void unstable_arcane_cell( special_effect_t& e )     // "can vary ... up to $s1*1.4": $s1, the size is not in the data
{ item_proc_hit( e, "unstable_arcane_cell", e.driver()->effectN( 1 ).average( e.item ), SCHOOL_ARCANE ); }
static void crude_wind_charm( special_effect_t& e )         // $s1 Nature over 384584's 8 sec, as one hit
{ item_proc_hit( e, "deathly_gusts", e.driver()->effectN( 1 ).average( e.item ), SCHOOL_NATURE ); }

// Huntmaster's Injector 224169: "increase your Critical Strike, Haste, or Mastery by $s2 for 10 sec, whichever is highest".
struct huntmasters_cb_t : public dbc_proc_callback_t
{
  std::vector<std::pair<stat_e, buff_t*>> buffs;
  huntmasters_cb_t( const special_effect_t& e ) : dbc_proc_callback_t( e.item, e ) {}
  void execute( const spell_data_t*, player_t*, action_state_t* ) override
  {
    static constexpr stat_e S[] = { STAT_CRIT_RATING, STAT_HASTE_RATING, STAT_MASTERY_RATING };
    const stat_e best = util::highest_stat( listener, S );
    for ( auto& [ st, b ] : buffs )
      if ( st == best )
        b->trigger();
  }
};
static void huntmasters_injector( special_effect_t& effect )
{
  effect.name_str = "huntmasters_infusion";
  effect.disable_buff();
  effect.disable_action();
  const double amount = effect.driver()->effectN( 2 ).average( effect.item );
  auto cb = new huntmasters_cb_t( effect );
  for ( auto [ st, tag ] : { std::pair{ STAT_CRIT_RATING, "crit" }, std::pair{ STAT_HASTE_RATING, "haste" }, std::pair{ STAT_MASTERY_RATING, "mastery" } } )
  {
    auto b = make_buff<stat_buff_t>( effect.player, std::string( "huntmasters_infusion_" ) + tag, effect.player->find_spell( 224170 ), effect.item );
    b->set_stat( st, amount );
    cb->buffs.emplace_back( st, b );
  }
}

// Mountain Rage Shaker 224164: Ettin's Brawn, a Strength stack (224167) every 0.5 sec for 10 sec, each lasting 10 sec.
static void mountain_rage_shaker( special_effect_t& effect )
{
  effect.name_str = "ettins_brawn";
  effect.disable_buff();
  effect.disable_action();
  auto stack = make_buff<stat_buff_t>( effect.player, "ettins_brawn", effect.player->find_spell( 224167 ), effect.item );
  struct cb_t : public dbc_proc_callback_t
  {
    buff_t* stack;
    cb_t( const special_effect_t& e, buff_t* s ) : dbc_proc_callback_t( e.item, e ), stack( s ) {}
    void execute( const spell_data_t*, player_t*, action_state_t* ) override
    {
      for ( int i = 1; i <= 20; i++ )
        make_event( *listener->sim, timespan_t::from_seconds( 0.5 * i ), [ this ]() { stack->trigger(); } );
    }
  };
  new cb_t( effect, stack );
}

// Fluctuating Arc Capacitor 231943: Strength from Lesser, Even or Greater Arc (231945-231947), one at random, 20 sec.
static void fluctuating_arc_capacitor( special_effect_t& effect )
{
  effect.name_str = "fluctuating_arc_capacitor";
  effect.disable_buff();
  effect.disable_action();
  struct cb_t : public dbc_proc_callback_t
  {
    std::vector<buff_t*> arcs;
    cb_t( const special_effect_t& e ) : dbc_proc_callback_t( e.item, e ) {}
    void execute( const spell_data_t*, player_t*, action_state_t* ) override
    {
      arcs[ listener->rng().range( arcs.size() ) ]->trigger();
    }
  };
  auto cb = new cb_t( effect );
  for ( unsigned id : { 231945u, 231946u, 231947u } )
    cb->arcs.push_back( make_buff<stat_buff_t>( effect.player, util::tokenize_fn( effect.player->find_spell( id )->name_cstr() ),
                                                effect.player->find_spell( id ), effect.item ) );
}

// BracketSim (5 Nov 2026): Talon of Al'ar (30448), driver 37507: "Your Arcane Shot ability increases the damage dealt
// by all other damaging shots by N for 6 sec" (Shot Power 37508, N its effect #1 at the trinket's item level). The
// flat bonus has no ability list in this client, so it lands as its own physical hit on each other ranged ability
// while the buff is up, doubled when that shot crits.
struct talon_arm_cb_t : public dbc_proc_callback_t
{
  talon_arm_cb_t( const special_effect_t& e ) : dbc_proc_callback_t( e.item, e ) {}
  void execute( const spell_data_t*, player_t*, action_state_t* s ) override
  {
    if ( s && s->action && util::str_compare_ci( s->action->data().name_cstr(), "Arcane Shot" ) )
      proc_buff->trigger();
  }
};

struct talon_hit_cb_t : public dbc_proc_callback_t
{
  buff_t* buff;
  action_t* hit;
  talon_hit_cb_t( const special_effect_t& e, buff_t* b, action_t* a ) : dbc_proc_callback_t( e.player, e ), buff( b ), hit( a ) {}
  void execute( const spell_data_t*, player_t*, action_state_t* s ) override
  {
    if ( !buff->check() || !s || !s->target || !s->action || s->action == hit ||
         util::str_compare_ci( s->action->data().name_cstr(), "Arcane Shot" ) || s->result_amount <= 0 )
      return;
    hit->base_dd_min = hit->base_dd_max = buff->check_value() * ( s->result == RESULT_CRIT ? 2.0 : 1.0 );
    hit->execute_on_target( s->target );
  }
};

static void talon_of_alar( special_effect_t& effect )
{
  effect.name_str     = "talon_of_alar";
  effect.proc_flags_  = PF_RANGED_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  effect.proc_chance_ = 1.0;
  effect.ppm_         = 0;
  const spell_data_t* power = effect.player->find_spell( 37508 );
  auto buff = buff_t::find( effect.player, "shot_power" );
  if ( !buff )
    buff = make_buff( effect.player, "shot_power", power, effect.item )
               ->set_default_value( power->effectN( 1 ).average( effect.item ) );
  effect.custom_buff = buff;
  effect.disable_action();
  new talon_arm_cb_t( effect );

  auto hit_effect          = new special_effect_t( effect.player );
  hit_effect->name_str     = "shot_power_damage";
  hit_effect->item         = effect.item;
  hit_effect->proc_flags_  = PF_RANGED_ABILITY;
  hit_effect->proc_flags2_ = PF2_ALL_HIT;
  hit_effect->proc_chance_ = 1.0;
  hit_effect->ppm_         = 0;
  hit_effect->disable_action();
  hit_effect->disable_buff();
  effect.player->special_effects.push_back( hit_effect );
  struct shot_power_hit_t : public generic_proc_t
  {
    shot_power_hit_t( const special_effect_t& e ) : generic_proc_t( e, "shot_power_hit", e.player->find_spell( 37508 ) )
    {
      school   = SCHOOL_PHYSICAL;
      may_crit = false;
      callbacks = false;
      base_dd_min = base_dd_max = 1;
    }
  };
  action_t* hit = create_proc_action<shot_power_hit_t>( "shot_power_hit", *hit_effect );
  new talon_hit_cb_t( *hit_effect, buff, hit );
}

/*
 * BracketSim (5 Nov 2026, batch 2 - the author: "keep looking into the remaining not coded ... Do everything properly"). The
 * all-items audit's next ~45 items whose numbers the client's data gives: the amount at the item's own level, the proc
 * rate / chance / cooldown from the driver. What the data cannot give is left out and named in each comment, so these
 * err low. Not here, with the reason: summons (no pet data - the PET rule), channels that lock the player (Torrent
 * Caller's Shell, Brimming Ember Shard, Goblin Dragon Gun: each deals less than the player would in the same seconds, so
 * not pressing is right; Hargal's Bladestorm: the data does not say what can be pressed during it), Buzzing Orb Core
 * (its stacks per second "can vary" - no rate in the data), Abyssal Trap (the boss never walks into
 * it), Moonwell Chalice (breaks on entering combat), Fungarian Mystic's Cluster (its Mastery goes to allies), Unstable
 * Elemental Confluence (no school or target in its data), "vs Demons / Undead / Beasts" bonuses (the sim's boss is
 * none), kill / PvP / damage-taken effects, Fear and The Sleeper (a Rogue ability list), Netherstrand Longbow.
 */

// Every stat an aura or PARTY aura gives at the item's level. The old jewelcrafted necklaces and Atiesh are party
// auras - the wearer included - which the generic builder skips, so they did nothing.
static std::vector<std::pair<stat_e, double>> item_spell_stats( const special_effect_t& e, const spell_data_t* s )
{
  std::vector<std::pair<stat_e, double>> out;
  for ( const auto& eff : s->effects() )
  {
    if ( eff.type() != E_APPLY_AURA && eff.type() != E_APPLY_AREA_AURA_PARTY )
      continue;
    const double v = eff.average( e.item );
    switch ( eff.subtype() )
    {
      case A_MOD_STAT:
        out.emplace_back( eff.misc_value1() == -1 ? STAT_ALL : static_cast<stat_e>( eff.misc_value1() + 1 ), v );
        break;
      case A_MOD_RATING:
        for ( stat_e st : util::translate_all_rating_mod( eff.misc_value1() ) )
          out.emplace_back( st, v );
        break;
      case A_MOD_DAMAGE_DONE:
        if ( eff.misc_value1() & 0x7E )
          out.emplace_back( STAT_SPELL_POWER, v );
        break;
      case A_MOD_ATTACK_POWER:
        out.emplace_back( STAT_ATTACK_POWER, v );
        break;
      default:
        break;
    }
  }
  return out;
}

static stat_buff_t* item_stat_buff( special_effect_t& e, const std::string& name, const spell_data_t* s )
{
  if ( auto b = dynamic_cast<stat_buff_t*>( buff_t::find( e.player, name ) ) )
    return b;
  auto b = make_buff<stat_buff_t>( e.player, name, s, e.item );
  b->stats.clear();
  for ( auto [ st, v ] : item_spell_stats( e, s ) )
    b->add_stat( st, v );
  return b;
}

// A stat aura that is on the whole fight: an equipped passive, or a 30 minute party buff used before the pull (its
// use is then not a button in the fight).
static void item_permanent_stats( special_effect_t& effect, const std::string& name )
{
  effect.name_str = name;
  auto b = item_stat_buff( effect, name, effect.driver() );
  b->set_duration( timespan_t::zero() );
  effect.player->register_combat_begin( b );
  effect.disable_buff();
  effect.disable_action();
  effect.type = SPECIAL_EFFECT_EQUIP;
}
static void therazanes_touch( special_effect_t& e )        { item_permanent_stats( e, "therazanes_touch" ); }
static void power_of_the_guardian( special_effect_t& e )   { item_permanent_stats( e, "power_of_the_guardian" ); }  // Atiesh
static void jewelcrafted_party_buff( special_effect_t& e ) // Amulet of the Moon, Eye of the Night, Embrace of the Dawn...
{ item_permanent_stats( e, util::tokenize_fn( e.driver()->name_cstr() ) ); }

// Corrupted Rings' Purified 310362: "Your damage and healing are increased by $s1%". Their corruption downsides act on
// kills, low health, movement or other targets - none in a single-target sim.
static void purified_corruption( special_effect_t& effect )
{
  effect.type = SPECIAL_EFFECT_NONE;
  if ( buff_t::find( effect.player, "purified" ) )  // the same aura from a second ring does not stack
    return;
  // Shown as a constant buff so the report says it is on.
  effect.player->register_combat_begin( make_buff( effect.player, "purified", effect.driver() )->set_duration( timespan_t::zero() ) );
  const double m = 1.0 + effect.driver()->effectN( 1 ).percent();
  for ( school_e s = SCHOOL_NONE; s < SCHOOL_MAX; s++ )
    effect.player->base.damage_multiplier[ s ] *= m;
}

// Savage Bow 378315: "Your pet ... deal $s1% more damage" (Modify Pet Damage Done%, the bow's level).
static void savage_inspiration( special_effect_t& effect )
{
  effect.player->base.pet_damage_multiplier *= 1.0 + effect.driver()->effectN( 1 ).average( effect.item ) / 100.0;
  effect.type = SPECIAL_EFFECT_NONE;
}

// "+N Weapon Damage" (Damage Done, physical): added to every weapon-based hit of each hand.
static void item_weapon_damage( special_effect_t& effect )
{
  const double v = effect.driver()->effectN( 1 ).average( effect.item );
  for ( weapon_t* w : { &effect.player->main_hand_weapon, &effect.player->off_hand_weapon } )
    if ( w->type != WEAPON_NONE )
      w->bonus_dmg += v;
  effect.type = SPECIAL_EFFECT_NONE;
}

// Nathrezim Acolyte's Band 331993: "Increase Shadow damage dealt by $s1" - Shadow spell power.
static void call_of_the_shadows( special_effect_t& effect )
{
  effect.player->bracketsim.school_spell_power[ SCHOOL_SHADOW ] += effect.driver()->effectN( 1 ).average( effect.item );
  effect.type = SPECIAL_EFFECT_NONE;
}

// On-use buffs.
static void twilight_serpent( special_effect_t& effect )   // 56184: spell power for 20 sec (its serpent left out)
{
  effect.custom_buff = item_stat_buff( effect, "twilight_serpent", effect.driver() );
  effect.disable_action();
}
static void gigantifier( special_effect_t& effect )        // 428791: damage done +$s1% for 15 sec
{
  auto b = make_buff( effect.player, "gigantifier", effect.driver() )
             ->set_default_value( effect.driver()->effectN( 1 ).percent() )
             ->add_invalidate( CACHE_PLAYER_DAMAGE_MULTIPLIER );
  effect.player->bracketsim.item_damage_pct_buffs.push_back( b );
  effect.custom_buff = b;
  effect.disable_action();
}
static void knick_of_time( special_effect_t& effect )      // 428803: haste +$s1% for 15 sec (the enemies' slow left out)
{
  auto b = make_buff( effect.player, "knick_of_time", effect.driver() )
             ->set_default_value( effect.driver()->effectN( 1 ).percent() )
             ->add_invalidate( CACHE_HASTE );
  effect.player->bracketsim.item_haste_pct_buffs.push_back( b );
  effect.custom_buff = b;
  effect.disable_action();
}

// A burst the item fires: `count` hits of `hit`, `gap` apart, starting `delay` after it is used or procs.
struct item_burst_t : public generic_proc_t
{
  action_t* hit;
  int count;
  timespan_t gap, delay;
  item_burst_t( const special_effect_t& e, util::string_view n, action_t* h, int c, timespan_t g, timespan_t d )
    : generic_proc_t( e, n, spell_data_t::nil() ), hit( h ), count( c ), gap( g ), delay( d )
  {
    callbacks = may_crit = may_miss = false;
    harmful = false;
    quiet = true;
    background = true;
  }
  void execute() override
  {
    player_t* t = target;
    for ( int i = 0; i < count; i++ )
    {
      timespan_t at = delay + gap * i;
      if ( at <= timespan_t::zero() )
        hit->execute_on_target( t );
      else
        make_event( *sim, at, [ this, t ]() { hit->execute_on_target( t->is_sleeping() ? player->target : t ); } );
    }
  }
};

static void item_use_burst( special_effect_t& effect, const std::string& name, double amount, school_e school, int count,
                            timespan_t gap, timespan_t delay, int targets, bool split, const spell_data_t* spell = nullptr )
{
  effect.name_str = name;
  effect.disable_buff();
  auto hit = flat_item_hit( effect, name, amount, school, targets, split, spell );
  effect.execute_action = create_proc_action<item_burst_t>( name + "_use", effect, hit, count, gap, delay );
}
static void alerages_reserve_keg( special_effect_t& e )    // 127793: $s2 every 0.5 sec for 6 sec to nearby enemies
{ item_use_burst( e, "alerages_reserve_keg", e.driver()->effectN( 2 ).average( e.item ), SCHOOL_FIRE, 12,
                  timespan_t::from_seconds( 0.5 ), timespan_t::zero(), -1, false ); }
static void magma_serpent_lure( special_effect_t& e )      // 408913: after $s2 sec, $s1 a second for $s3 sec, split
{
  const spell_data_t* d = e.player->find_spell( 408913 );
  item_use_burst( e, "magma_lure", d->effectN( 1 ).average( e.item ), SCHOOL_FIRE, as<int>( d->effectN( 3 ).base_value() ),
                  timespan_t::from_seconds( 1 ), timespan_t::from_seconds( d->effectN( 2 ).base_value() ), -1, true );
}
static void arathi_demolition_charge( special_effect_t& e ) // ${$<rolemult>*$445516s1} Fire split between all enemies
{
  const spell_data_t* d = e.player->find_spell( 445516 );
  item_use_burst( e, "arathi_demolition_charge", d->effectN( 1 ).average( e.item ) * role_mult( e.player ), SCHOOL_FIRE,
                  1, timespan_t::zero(), timespan_t::zero(), -1, true );
}
static void blastmaster3000( special_effect_t& e )         // "a random number" (1 to 3) of grenades: ONE, the lowest
{
  const spell_data_t* d = e.player->find_spell( 1214939 );
  item_use_burst( e, "blastmaster3000", d->effectN( 1 ).average( e.item ) * role_mult( e.player ), SCHOOL_FIRE,
                  1, timespan_t::zero(), timespan_t::zero(), -1, true );
}

// Friendship Censer 406459: one friend of three - $406477s3 Physical to the target (Angry Friend 406488), a heal (not
// simmed), or a random secondary stat +$406477s2 for 20 sec (Encouraging Friend 406485).
struct censing_friendship_t : public generic_proc_t
{
  action_t* punch;
  std::vector<buff_t*> stats;
  censing_friendship_t( const special_effect_t& e ) : generic_proc_t( e, "censing_friendship", spell_data_t::nil() )
  {
    callbacks = may_crit = may_miss = harmful = false;
    quiet = background = true;
    const spell_data_t* d = e.player->find_spell( 406477 );
    punch = create_proc_action<flat_item_hit_t>( "angry_friend", e, e.player->find_spell( 406488 ),
                                                 d->effectN( 3 ).average( e.item ), SCHOOL_PHYSICAL, 0, false );
    const spell_data_t* enc = e.player->find_spell( 406485 );
    for ( auto [ st, tag ] : { std::pair{ STAT_CRIT_RATING, "crit" }, std::pair{ STAT_HASTE_RATING, "haste" },
                               std::pair{ STAT_MASTERY_RATING, "mastery" }, std::pair{ STAT_VERSATILITY_RATING, "versatility" } } )
    {
      auto b = make_buff<stat_buff_t>( e.player, std::string( "encouraging_friend_" ) + tag, enc, e.item );
      b->stats.clear();
      b->add_stat( st, d->effectN( 2 ).average( e.item ) );
      stats.push_back( b );
    }
  }
  void execute() override
  {
    switch ( rng().range( 3 ) )
    {
      case 0: punch->execute_on_target( target ); break;
      case 1: stats[ rng().range( stats.size() ) ]->trigger(); break;
      default: break;  // the heal
    }
  }
};
static void friendship_censer( special_effect_t& effect )
{
  effect.name_str = "censing_friendship";
  effect.disable_buff();
  effect.execute_action = create_proc_action<censing_friendship_t>( "censing_friendship", effect );
}

// A damage-over-time the item applies: `per_tick` each tick of `spell` (its duration and tick time unless given).
struct flat_item_dot_t : public generic_proc_t
{
  bool burst_at_max = false;  // Sulfuric Burning: the last stack removes them all
  flat_item_dot_t( const special_effect_t& e, util::string_view n, const spell_data_t* s, double per_tick, school_e sch,
                   timespan_t duration, timespan_t tick )
    : generic_proc_t( e, n, s )
  {
    base_dd_min = base_dd_max = 0;
    base_td = per_tick;
    spell_power_mod.direct = attack_power_mod.direct = spell_power_mod.tick = attack_power_mod.tick = 0;
    if ( sch != SCHOOL_NONE )
      school = sch;
    if ( duration > timespan_t::zero() )
      dot_duration = duration;
    if ( tick > timespan_t::zero() )
      base_tick_time = tick;
    tick_may_crit = true;
    may_crit = false;
    hasted_ticks = false;
  }
  void execute() override
  {
    if ( burst_at_max )
    {
      dot_t* d = get_dot( target );
      if ( d->is_ticking() && d->current_stack() >= dot_max_stack - 1 )
      {
        d->cancel();
        return;
      }
    }
    generic_proc_t::execute();
  }
};

static flat_item_dot_t* item_dot( special_effect_t& effect, const std::string& name, const spell_data_t* s, double per_tick,
                                  school_e school = SCHOOL_NONE, timespan_t duration = timespan_t::zero(),
                                  timespan_t tick = timespan_t::zero() )
{
  if ( auto a = dynamic_cast<flat_item_dot_t*>( effect.player->find_action( name ) ) )
    return a;
  return debug_cast<flat_item_dot_t*>(
      create_proc_action<flat_item_dot_t>( name, effect, s, per_tick, school, duration, tick ) );
}

// Spirit-Rending Poison 1297145: $1297103u (5) stacks on the target, each $1297051s1 Nature every 2 sec for 30 sec.
struct spirit_rending_volley_t : public generic_proc_t
{
  action_t* dot;
  spirit_rending_volley_t( const special_effect_t& e, action_t* d ) : generic_proc_t( e, "spirit_rending_volley", spell_data_t::nil() ), dot( d )
  {
    callbacks = may_crit = may_miss = harmful = false;
    quiet = background = true;
  }
  void execute() override
  {
    player_t* t = target;
    make_event( *sim, timespan_t::from_seconds( 2 ), [ this, t ]() {
      for ( int i = 0; i < 5; i++ )
        dot->execute_on_target( t->is_sleeping() ? player->target : t );
    } );
  }
};
static void spirit_rending_poison( special_effect_t& effect )
{
  effect.name_str = "spirit_rending_poison";
  effect.disable_buff();
  const spell_data_t* s = effect.player->find_spell( 1297103 );
  auto d = item_dot( effect, "spirit_rending_poison", s, effect.player->find_spell( 1297051 )->effectN( 1 ).average( effect.item ),
                     SCHOOL_NATURE );
  d->dot_max_stack = s->max_stacks();
  effect.execute_action = create_proc_action<spirit_rending_volley_t>( "spirit_rending_volley", effect, d );
}

// Procs.
static void brain_damage_308776( special_effect_t& e )     // The Lobotomizer 172137: Brain Damage 308774 (its debuff left out)
{
  const spell_data_t* s = e.player->find_spell( 308774 );
  e.name_str = "brain_damage";
  e.disable_buff();
  e.execute_action = flat_item_hit( e, "brain_damage", s->effectN( 1 ).average( e.item ), SCHOOL_PHYSICAL, 0, false, s );
  new dbc_proc_callback_t( e.player, e );
}
static void puzzling_crypt_relic( special_effect_t& e )    // ${$s1*$<rolemult>} Physical split (Relic Overload 1283381)
{
  e.name_str = "relic_overload";
  e.disable_buff();
  e.execute_action = flat_item_hit( e, "relic_overload", e.driver()->effectN( 1 ).average( e.item ) * role_mult( e.player ),
                                    SCHOOL_PHYSICAL, -1, true, e.player->find_spell( 1283381 ) );
  new dbc_proc_callback_t( e.player, e );
}
static void volatile_crystal_shard( special_effect_t& e )  // $s1 Physical split (409002)
{
  e.name_str = "volatile_crystal_shard";
  e.disable_buff();
  e.execute_action = flat_item_hit( e, "volatile_crystal_shard", e.driver()->effectN( 1 ).average( e.item ), SCHOOL_PHYSICAL,
                                    -1, true, e.player->find_spell( 409002 ) );
  new dbc_proc_callback_t( e.player, e );
}
static void drakeforged_magma_charm( special_effect_t& e ) // "up to ${$s1*3}": three Magma Volleys (409095), 1.5 sec apart
{
  e.name_str = "magma_volley";
  e.disable_buff();
  auto hit = flat_item_hit( e, "magma_volley", e.driver()->effectN( 1 ).average( e.item ), SCHOOL_FIRE, 0, false,
                            e.player->find_spell( 409095 ) );
  e.execute_action = create_proc_action<item_burst_t>( "magma_volley_burst", e, hit, 3, timespan_t::from_seconds( 1.5 ),
                                                       timespan_t::zero() );
  new dbc_proc_callback_t( e.player, e );
}
static void deephunters_bloody_hook( special_effect_t& e ) // ${$<rolemult>*$s1} Physical when the hook retracts (449877, 4 sec);
{                                                          // the extra bleed from crits while hooked is left out
  e.name_str = "deephunters_bloody_hook";
  e.disable_buff();
  auto hit = flat_item_hit( e, "deephunters_bloody_hook", e.driver()->effectN( 1 ).average( e.item ) * role_mult( e.player ),
                            SCHOOL_PHYSICAL );
  e.execute_action = create_proc_action<item_burst_t>( "deephunters_bloody_hook_latch", e, hit, 1, timespan_t::zero(),
                                                       e.player->find_spell( 449877 )->duration() );
  new dbc_proc_callback_t( e.player, e );
}
static void bashful_book( special_effect_t& e )            // ${$<rolemult>*$s1} Arcane every 2 sec for 20 sec (1216424)
{
  e.name_str = "unpublished_steamy_romance_novel";
  e.disable_buff();
  e.proc_flags2_ = PF2_ALL_HIT | PF2_PERIODIC_DAMAGE;
  e.execute_action = item_dot( e, "unpublished_steamy_romance_novel", e.player->find_spell( 1216424 ),
                               e.driver()->effectN( 1 ).average( e.item ) * role_mult( e.player ), SCHOOL_ARCANE );
  new dbc_proc_callback_t( e.player, e );
}
static void suspended_sulfuric_droplet( special_effect_t& e ) // a Sulfuric Burning stack (406744): $s1 Fire every 2 sec
{
  e.name_str = "sulfuric_burning";
  e.disable_buff();
  e.proc_flags2_ = PF2_ALL_HIT | PF2_PERIODIC_DAMAGE;
  const spell_data_t* s = e.player->find_spell( 406744 );
  auto d = item_dot( e, "sulfuric_burning", s, e.driver()->effectN( 1 ).average( e.item ), SCHOOL_FIRE );
  d->dot_max_stack = s->max_stacks();
  d->burst_at_max = true;
  e.execute_action = d;
  new dbc_proc_callback_t( e.player, e );
}

// Ekrazathal's Colored Fang 376801: Red Magic Infusion (377544, 8 sec) - each spell then deals $s1 more Fire (377551).
static void ekrazathals_colored_fang( special_effect_t& effect )
{
  const spell_data_t* buff_spell = effect.player->find_spell( 377544 );
  effect.name_str = "red_magic_infusion";
  buff_t* buff = buff_t::find( effect.player, "red_magic_infusion" );
  if ( !buff )
    buff = make_buff( effect.player, "red_magic_infusion", buff_spell );
  effect.custom_buff = buff;
  effect.disable_action();
  new dbc_proc_callback_t( effect.item, effect );

  auto* extra = new special_effect_t( effect.player );
  extra->name_str     = "red_magic_infusion_damage";
  extra->type         = SPECIAL_EFFECT_EQUIP;
  extra->source       = SPECIAL_EFFECT_SOURCE_ITEM;
  extra->item         = effect.item;
  extra->spell_id     = buff_spell->id();
  extra->proc_flags_  = PF_MAGIC_SPELL | PF_NONE_HARMFUL;  // its damage half; the healing half is not simmed
  extra->proc_flags2_ = PF2_ALL_HIT;
  extra->proc_chance_ = 1.0;
  extra->ppm_         = 0;
  extra->disable_action();
  extra->disable_buff();
  effect.player->special_effects.push_back( extra );
  auto hit = flat_item_hit( *extra, "red_magic_infusion_damage", effect.driver()->effectN( 1 ).average( effect.item ),
                            SCHOOL_FIRE, 0, false, effect.player->find_spell( 377551 ) );
  new item_extra_hit_cb_t( *extra, hit, buff, SCHOOL_NONE );
}

// Glowing Endmire Stinger 328603: below $s2% health the target is stung for $329127s1 Shadow every 3 sec for 15 sec,
// once every $s4 sec (the leech's heal not simmed).
struct endmire_cb_t : public dbc_proc_callback_t
{
  double below;
  endmire_cb_t( const special_effect_t& e, double b ) : dbc_proc_callback_t( e.item, e ), below( b ) {}
  void trigger( const proc_data_t& data, player_t* t, action_state_t* s, proc_trigger_type_e type ) override
  {
    player_t* who = s && s->target ? s->target : t;
    if ( !who || who->health_percentage() >= below )
      return;
    dbc_proc_callback_t::trigger( data, t, s, type );
  }
};
static void glowing_endmire_stinger( special_effect_t& e )
{
  e.name_str = "leeching_sting";
  e.disable_buff();
  e.cooldown_ = timespan_t::from_seconds( e.driver()->effectN( 4 ).base_value() );
  const spell_data_t* s = e.player->find_spell( 329127 );
  e.execute_action = item_dot( e, "leeching_sting", s, s->effectN( 1 ).average( e.item ), SCHOOL_SHADOW, s->duration(),
                               s->effectN( 1 ).period() );
  new endmire_cb_t( e, e.driver()->effectN( 2 ).base_value() );
}

// Blade of Hatred 444410: "Dealing Fire damage has a chance to apply Seething Hate" - $s1 Shadow every 3 sec for 9 sec
// (444409 / 444466). Only Fire damage rolls the chance; the more-enemies bonus is left out.
struct fire_only_cb_t : public dbc_proc_callback_t
{
  fire_only_cb_t( const special_effect_t& e ) : dbc_proc_callback_t( e.item, e ) {}
  void trigger( const proc_data_t& data, player_t* t, action_state_t* s, proc_trigger_type_e type ) override
  {
    if ( !s || !s->action || !dbc::is_school( s->action->get_school(), SCHOOL_FIRE ) )
      return;
    dbc_proc_callback_t::trigger( data, t, s, type );
  }
};
static void blade_of_hatred( special_effect_t& e )
{
  e.name_str = "seething_hate";
  e.disable_buff();
  e.proc_flags2_ = PF2_ALL_HIT | PF2_PERIODIC_DAMAGE;
  const spell_data_t* s = e.player->find_spell( 444409 );
  e.execute_action = item_dot( e, "seething_hate", s, e.driver()->effectN( 1 ).average( e.item ), SCHOOL_SHADOW,
                               s->duration(), s->effectN( 1 ).period() );
  new fire_only_cb_t( e );
}

// Death Knight's Anguish 54695: 10% on a melee or ranged attack - Wracking Pains (54696, 20 sec), during which each attack
// adds an Oozing Wound stack (54697, Critical Strike, up to 10); the stacks go when Wracking Pains ends.
static void death_knights_anguish( special_effect_t& effect )
{
  auto oozing = make_buff<stat_buff_t>( effect.player, "oozing_wound", effect.player->find_spell( 54697 ), effect.item );
  auto wracking = make_buff( effect.player, "wracking_pains", effect.player->find_spell( 54696 ) )
                    ->set_stack_change_callback( [ oozing ]( buff_t*, int, int now ) { if ( now == 0 ) oozing->expire(); } );
  effect.name_str = "wracking_pains";
  effect.custom_buff = wracking;
  effect.disable_action();
  new dbc_proc_callback_t( effect.item, effect );

  auto* extra = new special_effect_t( effect.player );
  extra->name_str     = "oozing_wound";
  extra->type         = SPECIAL_EFFECT_EQUIP;
  extra->source       = SPECIAL_EFFECT_SOURCE_ITEM;
  extra->item         = effect.item;
  extra->spell_id     = 54696;
  extra->proc_flags_  = PF_MELEE | PF_MELEE_ABILITY | PF_RANGED | PF_RANGED_ABILITY;
  extra->proc_flags2_ = PF2_ALL_HIT;
  extra->proc_chance_ = 1.0;
  extra->ppm_         = 0;
  extra->disable_action();
  extra->disable_buff();
  effect.player->special_effects.push_back( extra );
  struct cb_t : public dbc_proc_callback_t
  {
    buff_t *gate, *stack;
    cb_t( const special_effect_t& e, buff_t* g, buff_t* s ) : dbc_proc_callback_t( e.player, e ), gate( g ), stack( s ) {}
    void execute( const spell_data_t*, player_t*, action_state_t* ) override
    {
      if ( gate->check() )
        stack->trigger();
    }
  };
  new cb_t( *extra, wracking, oozing );
}

// Apparatus of Khaz'goroth: melee crits give Titanic Power (96923, 5 stacks, 30 sec); the use (96934) spends 5 for
// 5 x $s1 of the highest of Critical Strike, Haste or Mastery for 15 sec (96927's duration). Used at 5 stacks only.
static void apparatus_titanic_power( special_effect_t& effect )
{
  effect.name_str = "titanic_power";
  buff_t* b = buff_t::find( effect.player, "titanic_power" );
  if ( !b )
    b = make_buff( effect.player, "titanic_power", effect.player->find_spell( 96923 ) );
  effect.custom_buff = b;
  effect.disable_action();
  effect.proc_flags2_ = PF2_CRIT;
  new dbc_proc_callback_t( effect.item, effect );
}
struct blessing_of_khazgoroth_t : public generic_proc_t
{
  buff_t* power;
  std::vector<std::pair<stat_e, buff_t*>> buffs;
  blessing_of_khazgoroth_t( const special_effect_t& e ) : generic_proc_t( e, "blessing_of_khazgoroth", spell_data_t::nil() )
  {
    callbacks = may_crit = may_miss = harmful = false;
    background = true;
    power = buff_t::find( e.player, "titanic_power" );
    if ( !power )
      power = make_buff( e.player, "titanic_power", e.player->find_spell( 96923 ) );
    const double amount = e.driver()->effectN( 1 ).average( e.item ) * power->max_stack();
    for ( auto [ st, tag ] : { std::pair{ STAT_CRIT_RATING, "crit" }, std::pair{ STAT_HASTE_RATING, "haste" }, std::pair{ STAT_MASTERY_RATING, "mastery" } } )
    {
      auto b = make_buff<stat_buff_t>( e.player, std::string( "blessing_of_the_shaper_" ) + tag, e.player->find_spell( 96927 ), e.item );
      b->stats.clear();
      b->add_stat( st, amount );
      buffs.emplace_back( st, b );
    }
  }
  bool ready() override
  {
    return power->check() >= power->max_stack() && generic_proc_t::ready();
  }
  void execute() override
  {
    static constexpr stat_e S[] = { STAT_CRIT_RATING, STAT_HASTE_RATING, STAT_MASTERY_RATING };
    const stat_e best = util::highest_stat( player, S );
    power->expire();
    for ( auto& [ st, b ] : buffs )
      if ( st == best )
        b->trigger();
  }
};
static void apparatus_blessing( special_effect_t& effect )
{
  effect.name_str = "blessing_of_khazgoroth";
  effect.disable_buff();
  effect.execute_action = create_proc_action<blessing_of_khazgoroth_t>( "blessing_of_khazgoroth", effect );
}

// Zandalarian Hero Charm 24658: Unstable Power (24659) - 12 stacks of spell power for 20 sec, one lost per spell cast.
static void zandalarian_hero_charm( special_effect_t& effect )
{
  const spell_data_t* s = effect.player->find_spell( 24659 );
  auto b = make_buff<stat_buff_t>( effect.player, "unstable_power", s, effect.item );
  b->set_initial_stack( s->max_stacks() );
  effect.custom_buff = b;
  effect.disable_action();

  auto* extra = new special_effect_t( effect.player );
  extra->name_str     = "unstable_power_cast";
  extra->type         = SPECIAL_EFFECT_EQUIP;
  extra->source       = SPECIAL_EFFECT_SOURCE_ITEM;
  extra->item         = effect.item;
  extra->spell_id     = 24659;
  extra->proc_flags_  = PF_MAGIC_SPELL | PF_NONE_HARMFUL | PF_MAGIC_HEAL | PF_NONE_HELPFUL;
  extra->proc_flags2_ = PF2_ALL_CAST;
  extra->proc_chance_ = 1.0;
  extra->ppm_         = 0;
  extra->disable_action();
  extra->disable_buff();
  effect.player->special_effects.push_back( extra );
  struct cb_t : public dbc_proc_callback_t
  {
    buff_t* buff;
    cb_t( const special_effect_t& e, buff_t* b ) : dbc_proc_callback_t( e.player, e ), buff( b ) {}
    void execute( const spell_data_t*, player_t*, action_state_t* ) override { buff->decrement(); }
  };
  new cb_t( *extra, b );
}

// Zandalarian Hero Medallion 24661: Restless Strength (24662) - each melee or ranged hit deals $24662m1 x the stacks
// left more (20 at first), then loses a stack.
static void zandalarian_hero_medallion( special_effect_t& effect )
{
  const spell_data_t* s = effect.player->find_spell( 24662 );
  auto b = make_buff( effect.player, "restless_strength", s )->set_initial_stack( s->max_stacks() );
  effect.custom_buff = b;
  effect.disable_action();

  auto* extra = new special_effect_t( effect.player );
  extra->name_str     = "restless_strength_hit";
  extra->type         = SPECIAL_EFFECT_EQUIP;
  extra->source       = SPECIAL_EFFECT_SOURCE_ITEM;
  extra->item         = effect.item;
  extra->spell_id     = 24662;
  extra->proc_flags_  = PF_MELEE | PF_MELEE_ABILITY | PF_RANGED | PF_RANGED_ABILITY;
  extra->proc_flags2_ = PF2_ALL_HIT;
  extra->proc_chance_ = 1.0;
  extra->ppm_         = 0;
  extra->disable_action();
  extra->disable_buff();
  effect.player->special_effects.push_back( extra );
  auto hit = flat_item_hit( *extra, "restless_strength", 0, SCHOOL_PHYSICAL, 0, false, s );
  struct cb_t : public dbc_proc_callback_t
  {
    buff_t* buff;
    action_t* hit;
    double per;
    cb_t( const special_effect_t& e, buff_t* b, action_t* h, double p ) : dbc_proc_callback_t( e.player, e ), buff( b ), hit( h ), per( p ) {}
    void execute( const spell_data_t*, player_t*, action_state_t* s ) override
    {
      if ( !buff->check() || !s || !s->target || s->action == hit )
        return;
      hit->base_dd_min = hit->base_dd_max = per * buff->check();
      hit->execute_on_target( s->target );
      buff->decrement();
    }
  };
  new cb_t( *extra, b, hit, s->effectN( 1 ).average( effect.item ) );
}

// Ashtongue talismans (Black Temple class trinkets) for the classes not already coded in their own module (Rogue,
// Hunter): a named ability rolls the talisman's chance. Mana returns are not simmed.
struct ashtongue_cb_t : public dbc_proc_callback_t
{
  struct row_t
  {
    std::string spell;
    double chance;
    buff_t* buff;
    action_t* dot;
  };
  std::vector<row_t> rows;
  ashtongue_cb_t( const special_effect_t& e ) : dbc_proc_callback_t( e.item, e ) {}
  void execute( const spell_data_t*, player_t*, action_state_t* s ) override
  {
    if ( !s || !s->action )
      return;
    for ( auto& r : rows )
    {
      if ( !util::str_compare_ci( s->action->data().name_cstr(), r.spell ) || !rng().roll( r.chance ) )
        continue;
      if ( r.buff )
        r.buff->trigger();
      if ( r.dot && s->target )
        r.dot->execute_on_target( s->target );
    }
  }
};
static ashtongue_cb_t* ashtongue( special_effect_t& effect, const char* name )
{
  effect.name_str = name;
  effect.disable_buff();
  effect.disable_action();
  effect.proc_chance_ = 1.0;
  effect.proc_flags2_ = PF2_ALL_HIT | PF2_PERIODIC_DAMAGE | PF2_PERIODIC_HEAL;
  return new ashtongue_cb_t( effect );
}
static buff_t* ashtongue_buff( special_effect_t& e, unsigned id )
{
  const spell_data_t* s = e.player->find_spell( id );
  return item_stat_buff( e, util::tokenize_fn( s->name_cstr() ), s );
}
static void ashtongue_equilibrium( special_effect_t& e )   // Druid: Mangle 40%, Starfire 25%, Rejuvenation 25%
{
  auto cb = ashtongue( e, "ashtongue_talisman_of_equilibrium" );
  cb->rows.push_back( { "Mangle", 0.40, ashtongue_buff( e, 40452 ), nullptr } );
  cb->rows.push_back( { "Starfire", 0.25, ashtongue_buff( e, 40445 ), nullptr } );
  cb->rows.push_back( { "Rejuvenation", 0.25, ashtongue_buff( e, 40446 ), nullptr } );
}
static void ashtongue_acumen( special_effect_t& e )        // Priest: Shadow Word: Pain / Renew ticks, 10% ($h)
{
  auto cb = ashtongue( e, "ashtongue_talisman_of_acumen" );
  const double h = e.driver()->proc_chance();
  cb->rows.push_back( { "Shadow Word: Pain", h, ashtongue_buff( e, 40441 ), nullptr } );
  cb->rows.push_back( { "Renew", h, ashtongue_buff( e, 40440 ), nullptr } );
}
static void ashtongue_vision( special_effect_t& e )        // Shaman: Stormstrike 50% attack power
{
  auto cb = ashtongue( e, "ashtongue_talisman_of_vision" );
  cb->rows.push_back( { "Stormstrike", 0.50, ashtongue_buff( e, 40466 ), nullptr } );
}
static void ashtongue_zeal( special_effect_t& e )          // Paladin: Judgment 50% - Enduring Judgment 40472, Holy over 8 sec
{
  auto cb = ashtongue( e, "ashtongue_talisman_of_zeal" );
  const spell_data_t* s = e.player->find_spell( 40472 );
  cb->rows.push_back( { "Judgment", 0.50, nullptr, item_dot( e, "enduring_judgment", s, s->effectN( 1 ).average( e.item ), SCHOOL_HOLY ) } );
}


// Mists of Pandaria Gladiator's two-handers 132586, "Increased PVP Power (2H PVP Weapon Budget)": "Increases your $pri by
// $s1 (Unique)" - the game shows it as a plain Equip line (Dreadful Gladiator's Greatsword: Primary Stat +39 at item
// level 15), on in PvE too. Its stat code (67108864) is new to the client data and was read as no stat, so it did
// nothing. Unique: two of them (Titan's Grip) give it once.
// 5 Nov 2026 (the author, the same night): "the mist gladiator pvp two handers don't work ingame so disable that its bugged" -
// the weapons' own stats work, this Equip line does nothing in the live game. Switched off; the code is kept below.
static void pvp_weapon_budget( special_effect_t& effect )
{
  effect.type = SPECIAL_EFFECT_NONE;
  static constexpr bool works_in_game = false;  // see above
  if ( !works_in_game )
    return;
  if ( buff_t::find( effect.player, "gladiators_weapon_primary_stat" ) )
    return;
  auto b = make_buff<stat_buff_t>( effect.player, "gladiators_weapon_primary_stat", effect.driver(), effect.item );
  b->stats.clear();
  b->add_stat( effect.player->convert_hybrid_stat( STAT_STR_AGI_INT ), effect.driver()->effectN( 1 ).average( effect.item ) );
  b->set_duration( timespan_t::zero() );
  effect.player->register_combat_begin( b );
}

// Fragmented Light Shard 1283377: each proc (5 RPPM, hasted) is a Light Fragment; the $s3th turns them into Blessing
// Light Shard (1283378) - Primary Stat +$s1 for 15 sec.
struct light_shard_cb_t : public dbc_proc_callback_t
{
  buff_t* fragments;
  buff_t* blessing;
  light_shard_cb_t( const special_effect_t& e, buff_t* f, buff_t* b ) : dbc_proc_callback_t( e.item, e ), fragments( f ), blessing( b ) {}
  void execute( const spell_data_t*, player_t*, action_state_t* ) override
  {
    fragments->trigger();
    if ( fragments->check() >= fragments->max_stack() )
    {
      fragments->expire();
      blessing->trigger();
    }
  }
};
static void fragmented_light_shard( special_effect_t& effect )
{
  effect.name_str = "light_fragment";
  auto fragments = make_buff( effect.player, "light_fragment", spell_data_t::nil() )
                     ->set_max_stack( as<int>( effect.driver()->effectN( 3 ).base_value() ) )
                     ->set_duration( timespan_t::zero() );
  auto blessing = make_buff<stat_buff_t>( effect.player, "blessing_light_shard", effect.player->find_spell( 1283378 ), effect.item );
  blessing->stats.clear();
  blessing->add_stat( effect.player->convert_hybrid_stat( STAT_STR_AGI_INT ), effect.driver()->effectN( 1 ).average( effect.item ) );
  effect.disable_buff();
  effect.disable_action();
  new light_shard_cb_t( effect, fragments, blessing );
}

// Warlords of Draenor legendary rings (level 40 in this client). Thorasus 187614, Maalus 187615, Nithramus 187611: "increasing
// damage dealt by ${$<WarlordsTrinketNerf>*$m1/100}% for 15 sec. When this effect ends, each empowered player unleashes a
// blast ... inflicting damage equal to ${$m1/100}% of all damage they dealt while empowered." WarlordsTrinketNerf is 1 below
// level 100. $m1 is the use spell's at the ring's level (48 at item level 17: +0.48%). Only the wearer is simmed (the rings
// of the rest of the group are not), the damage bonus is the wearer's own (not pets'), and the blast is the wearer's own
// damage only, split between the enemies it hits. Sanctus 187613: Versatility +$m1/100% for 15 sec (the shared damage and
// healing is not simmed).
struct savage_hallows_blast_t : public generic_proc_t
{
  savage_hallows_blast_t( const special_effect_t& e, const std::string& n, const spell_data_t* s ) : generic_proc_t( e, n, s )
  {
    background = true;
    callbacks = may_crit = false;
    may_miss = may_dodge = may_parry = may_block = false;
    aoe = -1;
    split_aoe_damage = true;
    spell_power_mod.direct = attack_power_mod.direct = 0;
  }
  // The stored damage already carries every multiplier.
  double composite_da_multiplier( const action_state_t* ) const override { return 1.0; }
  double composite_player_multiplier( const action_state_t* ) const override { return 1.0; }
  double composite_versatility( const action_state_t* ) const override { return 1.0; }
  double composite_persistent_multiplier( const action_state_t* ) const override { return 1.0; }
  double composite_target_multiplier( player_t* ) const override { return 1.0; }
  double composite_target_armor( const action_state_t* ) const override { return 0; }
};
// 5 Nov 2026: the Use works at level 40 and below only - the game shows it red, "(Requires level 40 or below)", on the author's
// level 50 warrior; the spell's data says the same (Max Aura Level 40). Above that the ring is its stats alone.
static bool savage_hallows_too_high( special_effect_t& effect )
{
  const unsigned cap = effect.driver()->max_aura_level();
  if ( cap > 0 && as<unsigned>( effect.player->true_level ) > cap )
  {
    effect.type = SPECIAL_EFFECT_NONE;
    return true;
  }
  return false;
}
static void savage_hallows_ring( special_effect_t& effect, unsigned buff_id, unsigned blast_id )
{
  if ( savage_hallows_too_high( effect ) )
    return;
  const double pct = effect.driver()->effectN( 1 ).average( effect.item ) / 100.0 / 100.0;
  const std::string name = util::tokenize_fn( effect.driver()->name_cstr() );
  auto blast = new savage_hallows_blast_t( effect, name + "_blast", effect.player->find_spell( blast_id ) );
  auto stored = std::make_shared<double>( 0.0 );
  auto b = make_buff( effect.player, name, effect.player->find_spell( buff_id ) )
             ->set_default_value( pct )
             ->add_invalidate( CACHE_PLAYER_DAMAGE_MULTIPLIER )
             ->set_stack_change_callback( [ blast, stored, pct ]( buff_t*, int old, int now ) {
               if ( old == 0 && now > 0 )
                 *stored = 0;
               else if ( now == 0 && *stored > 0 && !blast->player->is_sleeping() && !blast->target->is_sleeping() )
               {
                 blast->base_dd_min = blast->base_dd_max = *stored * pct;
                 blast->execute();
               }
             } );
  effect.player->bracketsim.item_damage_pct_buffs.push_back( b );
  effect.player->assessor_out_damage.add( assessor::TARGET_DAMAGE + 1, [ b, stored, blast ]( result_amount_type, action_state_t* s ) {
    if ( b->check() && s->action != blast && s->result_amount > 0 )
      *stored += s->result_amount;
    return assessor::CONTINUE;
  } );
  effect.custom_buff = b;
  effect.cooldown_ = timespan_t::from_seconds( 120 );  // "(2 min shared cooldown)" - in the text only
  effect.disable_action();
}
static void thorasus( special_effect_t& e )  { savage_hallows_ring( e, 187619, 187624 ); }
static void maalus( special_effect_t& e )    { savage_hallows_ring( e, 187620, 187626 ); }
static void nithramus( special_effect_t& e ) { savage_hallows_ring( e, 187616, 187625 ); }
static void sanctus( special_effect_t& e )
{
  if ( savage_hallows_too_high( e ) )
    return;
  e.custom_buff = make_buff( e.player, "sanctus", e.player->find_spell( 187617 ) )
                    ->set_default_value( e.driver()->effectN( 1 ).average( e.item ) / 100.0 / 100.0 )
                    ->set_pct_buff_type( STAT_PCT_BUFF_VERSATILITY );
  e.cooldown_ = timespan_t::from_seconds( 120 );
  e.disable_action();
}

/*
 * BracketSim, 6 Nov 2026 - CHANNELLED ITEMS (the author: "i want the channeled items coded in anyway even if the sim doesn't
 * press it ... if they ever do become good we just have to add it into the APL or people who do their own custom APLs
 * can at least have them pressed"). Each is a channel: the player does nothing else and auto attacks pause while it
 * runs. They deal less than the player's own rotation in the same seconds, so they are MANUAL ONLY: never pressed by a
 * slot line, use_items or the auto-press - only by a line naming the item (use_item,name=torrent_callers_shell). The
 * amounts are the client's at the item's own level; what the data cannot give is named in each comment.
 */
struct bs_item_channel_t : public generic_proc_t
{
  action_t* finisher = nullptr;
  bs_item_channel_t( const special_effect_t& e, util::string_view n, const spell_data_t* s, timespan_t duration,
                     timespan_t period, bool tick_zero_, action_t* tick )
    : generic_proc_t( e, n, s )
  {
    channeled = true;
    harmful = false;
    may_miss = may_crit = false;
    base_dd_min = base_dd_max = 0;
    spell_power_mod.direct = attack_power_mod.direct = 0;
    dot_duration = duration;
    base_tick_time = period;
    tick_zero = want_tick_zero = tick_zero_;
    tick_action = tick;
    tick->dual = true;
    tick->stats = stats;
  }
  bool want_tick_zero = false;
  void init() override
  {
    generic_proc_t::init();
    tick_zero = want_tick_zero; tick_on_application = false;  // the data's "Extra Initial Period" flag would add one; the count is set per item
  }
  void execute() override
  {
    generic_proc_t::execute();
    event_t::cancel( player->readying );
    player->reset_auto_attacks( composite_dot_duration( execute_state ) );
  }
  void last_tick( dot_t* d ) override
  {
    bool was_channeling = player->channeling == this;
    generic_proc_t::last_tick( d );
    if ( finisher && d->remains() <= timespan_t::zero() )
      finisher->execute_on_target( d->target );
    if ( was_channeling && !player->readying )
      player->schedule_ready( rng().gauss( sim->channel_lag ) );
  }
};
static void bs_manual_only( special_effect_t& effect )
{
  if ( effect.item )
    effect.player->bracketsim.manual_use_items.push_back( effect.item->parsed.data.id );
}

// Torrent Caller's Shell 200552, Use 390458 (2.5 min): "Channel torrents around you dealing ${$s1*($390459d/$390459t1)}
// nature damage to nearby enemies over 3 sec. Then unleash a powerful blast dealing $s2 nature damage split between all
// nearby enemies." Six ticks of $s1 (the text's count; the channel's extra first tick is not counted), then $s2 split.
static void torrent_callers_shell( special_effect_t& effect )
{
  bs_manual_only( effect );
  const spell_data_t* chan = effect.player->find_spell( 390459 );
  auto tick = flat_item_hit( effect, "torrent_callers_shell_tick", effect.driver()->effectN( 1 ).average( effect.item ),
                             SCHOOL_NATURE, -1, false, effect.player->find_spell( 390497 ) );
  auto c = new bs_item_channel_t( effect, "torrent_callers_shell", chan, 3_s, 500_ms, false, tick );
  c->finisher = flat_item_hit( effect, "torrent_callers_shell_blast", effect.driver()->effectN( 2 ).average( effect.item ),
                               SCHOOL_NATURE, -1, true, effect.driver() );
  effect.disable_buff();
  effect.execute_action = c;
}

// Brimming Ember Shard 175733 / 181360, Use 336866 Ember Focus (1.5 min): a 6 sec channel, a tick every 1.2 sec with
// one at the start (6 ticks), "dealing up to ${$343538s1} Holy damage over 6 sec split amongst enemies caught in the
// beam" - $s1 / 6 a tick, split between all enemies (1 target: all of it). "Increased slightly for each target hit" is
// not simmed (no amount given).
static void brimming_ember_shard( special_effect_t& effect )
{
  bs_manual_only( effect );
  const double total = effect.player->find_spell( 343538 )->effectN( 1 ).average( effect.item );
  auto tick = flat_item_hit( effect, "ember_focus_tick", total / 6.0, SCHOOL_HOLY, -1, true,
                             effect.player->find_spell( 343540 ) );
  effect.disable_buff();
  effect.execute_action = new bs_item_channel_t( effect, "ember_focus", effect.driver(), 6_s, 1200_ms, true, tick );
}

// Goblin Dragon Gun 10727, Use 13183 (5 min): a 10 sec channel, "Deals $13184s1 fire damage" every second to all
// targets in a cone. "That is unless it explodes" - the chance is not in the data, so it never explodes here.
static void goblin_dragon_gun( special_effect_t& effect )
{
  bs_manual_only( effect );
  const spell_data_t* d = effect.player->find_spell( 13184 );
  auto tick = flat_item_hit( effect, "goblin_dragon_gun_tick", d->effectN( 1 ).average( effect.item ), SCHOOL_FIRE, -1,
                             false, d );
  effect.disable_buff();
  effect.execute_action = new bs_item_channel_t( effect, "goblin_dragon_gun", effect.driver(), 10_s, 1_s, false, tick );
}

// Hargal's Favorite Trinket 140161, Use 222634 Bladestorm: 6 sec, a tick every second with one at the start (the text's
// 7 hits), each "$225308s1 Physical" to all within 8 yards with the main hand, plus "$225307" with the off hand when
// the wearer dual wields (Fury). Only defensives can be used during it; haste shortens it and its ticks alike, so the
// 7 hits stay 7. Armor applies.
static void hargals_bladestorm( special_effect_t& effect )
{
  bs_manual_only( effect );
  double per_tick = effect.player->find_spell( 225308 )->effectN( 1 ).average( effect.item );
  if ( effect.player->items[ SLOT_OFF_HAND ].active() &&
       effect.player->items[ SLOT_OFF_HAND ].parsed.data.item_class == ITEM_CLASS_WEAPON )
    per_tick += effect.player->find_spell( 225307 )->effectN( 1 ).average( effect.item );
  auto tick = flat_item_hit( effect, "hargals_bladestorm_tick", per_tick, SCHOOL_PHYSICAL, -1, false,
                             effect.player->find_spell( 225308 ) );
  auto c = new bs_item_channel_t( effect, "hargals_bladestorm", effect.driver(), 6_s, 1_s, true, tick );
  c->hasted_ticks = true;
  effect.disable_buff();
  effect.execute_action = c;
}

// ---- Batch 3 (6 Nov 2026): items whose own spell is MISSING from the client data the engine ships with, so they did
// nothing. Every number is the item's tooltip read at item levels 10-100 and fitted to the game's item-level tables:
// `col` 0 = damage_replace_stat, 1 = damage_secondary, 2-6 = the epic budget columns; the factor fits every level from
// 30 to 100 within 1-3%. Below the level where the tooltip stops falling (`floor`) the floor's value is used. Proc rates,
// cooldowns and durations are the tooltip's. Where the text is vague the narrower reading is used (white swings only for
// "your weapon attack", melee only for "when struck"), so these err low.
static double bs_legacy_amount( const special_effect_t& e, int col, double coeff, unsigned floor_ilvl )
{
  unsigned il = e.item ? e.item->item_level() : floor_ilvl;
  il = std::max( il, floor_ilvl );
  const auto& rp = e.player->dbc->random_property( il );
  double v = col == 0 ? rp.damage_replace_stat : col == 1 ? rp.damage_secondary : rp.p_epic[ col - 2 ];
  return coeff * v;
}

static void bs_nodata_proc( special_effect_t& effect, uint64_t flags, uint64_t flags2, double chance, timespan_t icd )
{
  effect.proc_flags_  = flags;
  effect.proc_flags2_ = flags2;
  effect.proc_chance_ = chance;
  effect.ppm_         = 0;
  effect.cooldown_    = icd;
}

// A flat hit on a proc (the attacker, for "when struck").
static void bs_nodata_hit( special_effect_t& effect, const std::string& name, double amount, school_e school,
                           int targets, uint64_t flags, double chance, timespan_t icd = timespan_t::zero(),
                           uint64_t flags2 = PF2_ALL_HIT )
{
  bs_nodata_proc( effect, flags, flags2, chance, icd );
  effect.name_str = name;
  effect.disable_buff();
  effect.execute_action = flat_item_hit( effect, name, amount, school, targets, false, spell_data_t::nil() );
  new dbc_proc_callback_t( effect.player, effect );
}

// A stat buff on a proc.
static void bs_nodata_stat_proc( special_effect_t& effect, const std::string& name, stat_e stat, double amount,
                                 timespan_t duration, uint64_t flags, double chance, timespan_t icd )
{
  bs_nodata_proc( effect, flags, PF2_ALL_HIT, chance, icd );
  effect.name_str    = name;
  effect.custom_buff = create_buff<stat_buff_t>( effect.player, name, spell_data_t::nil(), effect.item )
                           ->add_stat( stat, amount )
                           ->set_duration( duration );
  new dbc_proc_callback_t( effect.player, effect );
}

// An on-use stat buff (pressed like any on-use item).
static void bs_nodata_use_stat( special_effect_t& effect, const std::string& name,
                                const std::vector<std::pair<stat_e, double>>& stats, timespan_t duration,
                                timespan_t cd )
{
  effect.cooldown_ = cd;
  effect.name_str  = name;
  auto b = create_buff<stat_buff_t>( effect.player, name, spell_data_t::nil(), effect.item );
  for ( const auto& s : stats )
    b->add_stat( s.first, s.second );
  b->set_duration( duration );
  effect.custom_buff = b;
}

// An on-use: an optional first hit, then `n` hits `gap` apart (a short burn), all in one report row.
struct bs_burst_t : public generic_proc_t
{
  action_t* first;
  action_t* tick;
  int n;
  timespan_t gap;
  bs_burst_t( const special_effect_t& e, util::string_view name, action_t* first_, action_t* tick_, int n_,
              timespan_t gap_ )
    : generic_proc_t( e, name, spell_data_t::nil() ), first( first_ ), tick( tick_ ), n( n_ ), gap( gap_ )
  {
    harmful = false;
    may_miss = may_crit = false;
    base_dd_min = base_dd_max = 0;
    if ( first )
      first->stats = stats;
    if ( tick )
      tick->stats = stats;
  }
  void execute() override
  {
    generic_proc_t::execute();
    player_t* t = target;
    if ( first )
      first->execute_on_target( t );
    for ( int i = 1; i <= n; i++ )
      make_event( *sim, gap * i, [ this, t ]() {
        if ( !t->is_sleeping() )
          tick->execute_on_target( t );
      } );
  }
};

static void bs_nodata_use_hit( special_effect_t& effect, const std::string& name, double amount, school_e school,
                               int targets, timespan_t cd )
{
  effect.cooldown_ = cd;
  effect.name_str  = name;
  effect.disable_buff();
  effect.execute_action = flat_item_hit( effect, name, amount, school, targets, false, spell_data_t::nil() );
}

// Helm of Fire 8348, Use 10578 (5 min): "Hurls a fiery ball that causes 43 Fire damage and an additional 3 damage over
// 8 sec" (item level 13; 73 / 6 at 30). The burn is 4 ticks, 2 sec apart, that cannot crit.
static void bs_helm_of_fire( special_effect_t& effect )
{
  effect.cooldown_ = 5_min;
  effect.disable_buff();
  auto hit  = flat_item_hit( effect, "helm_of_fire_hit", bs_legacy_amount( effect, 1, 17.9061, 20 ), SCHOOL_FIRE, 0,
                             false, spell_data_t::nil() );
  auto burn = flat_item_hit( effect, "helm_of_fire_burn", bs_legacy_amount( effect, 1, 1.4502, 14 ) / 4.0,
                             SCHOOL_FIRE, 0, false, spell_data_t::nil() );
  burn->may_crit = false;
  burn->round_base_dmg = false;  // 1.5 a tick at item level 30 - the engine would round it to 1
  effect.execute_action = create_proc_action<bs_burst_t>( "helm_of_fire", effect, hit, burn, 4, 2_s );
}

// Cloak of Fire 14134, Use 18364 (2 min): "Deals 1 Fire damage every 5 sec to all nearby enemies for 15 sec" (13; 3 at
// 30) - 3 ticks.
static void bs_cloak_of_fire( special_effect_t& effect )
{
  effect.cooldown_ = 2_min;
  effect.disable_buff();
  auto tick = flat_item_hit( effect, "cloak_of_fire_tick", bs_legacy_amount( effect, 1, 0.7956, 1 ), SCHOOL_FIRE, -1,
                             false, spell_data_t::nil() );
  effect.execute_action = create_proc_action<bs_burst_t>( "cloak_of_fire", effect, nullptr, tick, 3, 5_s );
}

// Fire Eater's Guide 43660, Use 59197 (2 min): "Breathe fire on enemies in front of you, dealing 19 Fire damage" (13;
// 47 at 30) - each enemy in front.
static void bs_fire_eaters_guide( special_effect_t& effect )
{
  bs_nodata_use_hit( effect, "fire_eaters_guide", bs_legacy_amount( effect, 0, 11.5381, 17 ), SCHOOL_FIRE, -1, 2_min );
}

// Stormbound Tome 43663, Use 59199 (2 min): "Shocks an enemy for 33 Nature damage" (13; 54 at 30).
static void bs_stormbound_tome( special_effect_t& effect )
{
  bs_nodata_use_hit( effect, "stormbound_tome", bs_legacy_amount( effect, 0, 13.1152, 21 ), SCHOOL_NATURE, 0, 2_min );
}

// Manual of Clouds 43664, Use 60060 (5 min): "Increases your Versatility by 29 for 1 min" (13; 33 at 30).
static void bs_manual_of_clouds( special_effect_t& effect )
{
  bs_nodata_use_stat( effect, "manual_of_clouds",
                      { { STAT_VERSATILITY_RATING, bs_legacy_amount( effect, 4, 4.3052, 20 ) } }, 1_min, 5_min );
}

// Tome of Kings 43656, Use 59191 (10 min): "Increases your stats by 3 for 1 min" (12; 7 at 30) - Strength, Agility,
// Intellect and Stamina.
static void bs_tome_of_kings( special_effect_t& effect )
{
  const double a = bs_legacy_amount( effect, 5, 1.008, 1 );
  bs_nodata_use_stat( effect, "tome_of_kings",
                      { { STAT_STRENGTH, a }, { STAT_AGILITY, a }, { STAT_INTELLECT, a }, { STAT_STAMINA, a } }, 1_min,
                      10_min );
}

// Bulwark of Kings 28484, Use 144300 (30 min): "Temporarily Increases Health by 70 and Strength by 7 for 15 sec" (14; 82
// / 8 at 30). The health is left out.
static void bs_bulwark_of_kings( special_effect_t& effect )
{
  bs_nodata_use_stat( effect, "bulwark_of_kings", { { STAT_STRENGTH, bs_legacy_amount( effect, 1, 2.011, 23 ) } },
                      15_s, 30_min );
}

// Cloudkeeper Legplates 14554, Use 18787 (15 min): "Increases attack power by 47 for 30 sec" (80; 19 at 30).
static void bs_cloudkeeper_legplates( special_effect_t& effect )
{
  bs_nodata_use_stat( effect, "cloudkeeper_legplates",
                      { { STAT_ATTACK_POWER, bs_legacy_amount( effect, 5, 2.768, 21 ) } }, 30_s, 15_min );
}

// Circlet of Arcane Might 24123, Equip 32980: "2% chance on successful spellcast to increase your spell power by 13 for
// 15 sec" (14; 14 at 30) - harmful spells that land.
static void bs_circlet_of_arcane_might( special_effect_t& effect )
{
  bs_nodata_stat_proc( effect, "circlet_of_arcane_might", STAT_SPELL_POWER, bs_legacy_amount( effect, 3, 1.3379, 20 ),
                       15_s, PF_MAGIC_SPELL | PF_NONE_HARMFUL, 0.02, timespan_t::zero() );
}

// Robe of the Elder Scribes 28602, Equip 34598: "a chance when your harmful spells land to increase spell power by 130
// for 10 sec (Proc chance: 20%, 50s cooldown)" - 130 at every item level.
static void bs_robe_of_the_elder_scribes( special_effect_t& effect )
{
  bs_nodata_stat_proc( effect, "power_of_arcanagos", STAT_SPELL_POWER, 130.0, 10_s, PF_MAGIC_SPELL | PF_NONE_HARMFUL,
                       0.20, 50_s );
}

// Red Whelp Gloves 7284, Equip 9233: "5% chance of dealing 1 Fire damage on a successful melee attack" (11; 6 at 30).
static void bs_red_whelp_gloves( special_effect_t& effect )
{
  bs_nodata_hit( effect, "red_whelp_gloves", bs_legacy_amount( effect, 1, 1.5588, 1 ), SCHOOL_FIRE, 0,
                 PF_MELEE | PF_MELEE_ABILITY, 0.05 );
}

// Fiery Plate Gauntlets 12631, Equip 7721: "Adds 4 fire damage to your weapon attack" - 4 at every item level; each
// white swing that lands.
static void bs_fiery_plate_gauntlets( special_effect_t& effect )
{
  bs_nodata_hit( effect, "fiery_plate_gauntlets", 4.0, SCHOOL_FIRE, 0, PF_MELEE, 1.0 );
}

// Storm Gauntlets 12632, Equip 16615: "Adds 3 Lightning damage to your melee attacks" - 3 at every item level; each white
// swing that lands.
static void bs_storm_gauntlets( special_effect_t& effect )
{
  bs_nodata_hit( effect, "storm_gauntlets", 3.0, SCHOOL_NATURE, 0, PF_MELEE, 1.0 );
}

// "When struck in combat" shields, off-hands, belts and cloaks: the attacker is hit; melee hits taken only.
static void bs_grand_marshals_aegis( special_effect_t& effect )  // 18825 + replicas, 13959: 5%, 7 Nature (44; 5 at 30)
{
  bs_nodata_hit( effect, "grand_marshals_aegis", bs_legacy_amount( effect, 1, 1.1412, 20 ), SCHOOL_NATURE, 0,
                 PF_MELEE_TAKEN, 0.05 );
}
static void bs_vile_protector( special_effect_t& effect )  // 7747, 7619: 1%, 5 Shadow (12; 25 at 30)
{
  bs_nodata_hit( effect, "vile_protector", bs_legacy_amount( effect, 1, 6.1363, 1 ), SCHOOL_SHADOW, 0, PF_MELEE_TAKEN,
                 0.01 );
}
static void bs_totem_of_infliction( special_effect_t& effect )  // 1131, 7617: 1%, 5 Shadow (11; 29 at 30)
{
  bs_nodata_hit( effect, "totem_of_infliction", bs_legacy_amount( effect, 0, 7.1498, 1 ), SCHOOL_SHADOW, 0,
                 PF_MELEE_TAKEN, 0.01 );
}
static void bs_girdle_of_reprisal( special_effect_t& effect )  // 11861, 144320: 1%, 5 Shadow (13; 29 at 30)
{
  bs_nodata_hit( effect, "girdle_of_reprisal", bs_legacy_amount( effect, 0, 7.1498, 1 ), SCHOOL_SHADOW, 0,
                 PF_MELEE_TAKEN, 0.01 );
}
static void bs_skullflame_drain( special_effect_t& effect )  // 1168, 18815: 3%, "stealing 3 life" (13; 4 at 30)
{
  bs_nodata_hit( effect, "skullflame_drain", bs_legacy_amount( effect, 1, 1.0025, 17 ), SCHOOL_SHADOW, 0,
                 PF_MELEE_TAKEN, 0.03 );
}
static void bs_skullflame_fire( special_effect_t& effect )  // 1168, 18816: 1%, 9 Fire to all around (13; 13 at 30)
{
  bs_nodata_hit( effect, "skullflame_fire", bs_legacy_amount( effect, 1, 3.0076, 21 ), SCHOOL_FIRE, -1, PF_MELEE_TAKEN,
                 0.01 );
}
static void bs_venomous_tome( special_effect_t& effect )  // 38579, 51414: 15%, 45s cd, 148 Nature (74; 29 at 30)
{
  bs_nodata_hit( effect, "venomous_tome", bs_legacy_amount( effect, 1, 7.1429, 1 ), SCHOOL_NATURE, 0, PF_MELEE_TAKEN,
                 0.15, 45_s );
}
static void bs_cloak_of_flames( special_effect_t& effect )  // 3475, 144317: every melee hit taken, 3 Fire (80; ~1 at 30)
{
  bs_nodata_hit( effect, "cloak_of_flames", bs_legacy_amount( effect, 1, 0.1, 1 ), SCHOOL_FIRE, 0, PF_MELEE_TAKEN, 1.0 );
  effect.execute_action->round_base_dmg = false;  // ~0.4 at item level 30 - would round to 0
}
static void bs_bonespike_shoulder( special_effect_t& effect )  // 12588, 16550: a melee crit taken, 7 dmg (13; 9 at 30)
{
  bs_nodata_hit( effect, "bonespike_shoulder", bs_legacy_amount( effect, 1, 2.2375, 21 ), SCHOOL_PHYSICAL, 0,
                 PF_MELEE_TAKEN, 1.0, timespan_t::zero(), PF2_CRIT );
}

// Beastmaster's Gloves 22015 (27043): "Increases your pet's critical strike chance by 2%"; Beastmaster's Boots 22061
// (27206): "Increases damage dealt by your pet by 3%". Pets only, not guardians. Read in pet_t::pet_crit and
// player_t::composite_player_pet_damage_multiplier.
static void bs_beastmasters_gloves( special_effect_t& effect )
{
  effect.player->bracketsim.pet_crit_pct += 0.02;
  effect.type = SPECIAL_EFFECT_NONE;
}
static void bs_beastmasters_boots( special_effect_t& effect )
{
  effect.player->bracketsim.pet_damage_pct += 0.03;
  effect.type = SPECIAL_EFFECT_NONE;
}

// Paladin PvP gloves (23: Crusader's, Grand Marshal's / High Warlord's, Marshal's / General's, Chancellor's, Blood Guard's /
// Knight-Lieutenant's, Gladiator's and replicas): "Increases the Holy damage of your Judgments by N" - added to Judgment's hit
// (paladin judgment_t::bonus_da). Six spells, each fitted to its tooltip at item levels 13-80 (every level rounds to the
// tooltip): 23300 4 at 30, 144306 7, 144307 5, 144308 7, 144309 8, 144310 4. the author, 6 Nov 2026: they work in game.
template <int COL, int C10000, unsigned FLOOR>
static void bs_judgment_gloves( special_effect_t& effect )
{
  effect.player->bracketsim.judgment_holy_bonus += bs_legacy_amount( effect, COL, C10000 / 10000.0, FLOOR );
  effect.type = SPECIAL_EFFECT_NONE;
}

// Shaman PvP gloves (Chancellor's / Gladiator's / Grand Marshal's Linked Gauntlets...), Equip 33020: "Increases the damage
// done by your Lightning Shield by 8%" - 8% at every item level (shaman lightning shield damage actions). the author, 6 Nov 2026:
// works in game.
// Spark of Hope 45703 / 156277, equip 65010: "Reduces the base mana cost of your spells by $s1" (Modify Power Cost,
// magic schools). The value is the client's at the item's level; applied in action_t::cost() before cost multipliers.
static void bs_spark_of_hope( special_effect_t& effect )
{
  effect.player->bracketsim.flat_mana_cost_reduction += std::fabs( effect.driver()->effectN( 1 ).average( effect.item ) );
  effect.type = SPECIAL_EFFECT_NONE;
}

// Circle of Flame 231412, Use 470626 (1 min): "Channels $s2 health into $s1 mana every $t1 sec for $d" - a 10 sec channel,
// 10 ticks of $s1 mana (the client's at the item's level). The health cost is not simmed (no healing is). Like the other
// channels it stops casting while it runs, so it is MANUAL ONLY: pressed only by a line naming it.
struct bs_mana_tick_t : public generic_proc_t
{
  double amount; gain_t* g;
  bs_mana_tick_t( const special_effect_t& e, util::string_view n, double a )
    : generic_proc_t( e, n, e.driver() ), amount( a ), g( e.player->get_gain( n ) )
  {
    harmful = false; may_miss = may_crit = callbacks = false;
    base_dd_min = base_dd_max = 0; spell_power_mod.direct = attack_power_mod.direct = 0;
    base_td = 0; dot_duration = 0_ms; base_tick_time = 0_ms; channeled = false;
  }
  void execute() override { generic_proc_t::execute(); player->resource_gain( RESOURCE_MANA, amount, g, this ); }
};
static void bs_circle_of_flame( special_effect_t& effect )
{
  bs_manual_only( effect );
  auto tick = new bs_mana_tick_t( effect, "circle_of_flame_mana", effect.driver()->effectN( 1 ).average( effect.item ) );
  effect.execute_action = new bs_item_channel_t( effect, "circle_of_flame", effect.driver(), 10_s, 1_s, false, tick );
  effect.disable_buff();
}

// Circle of Flame (classic copy 11808, spell 17447): its spell is missing from the client data - no effect.
static void bs_no_effect( special_effect_t& effect )
{ effect.type = SPECIAL_EFFECT_NONE; }

static void bs_lightning_shield_gloves( special_effect_t& effect )
{
  effect.player->bracketsim.lightning_shield_pct += 0.08;
  effect.type = SPECIAL_EFFECT_NONE;
}

// Dragonwrath, Tarecgosa's Rest, item 71086 - the Firelands caster legendary.
//
// the author, 12 September 2026: "can you also code into the engine wrath of
// terragosa from the firelands legendary staff thx". He has it on a level 30
// shaman, enchanted with Torrent of Elements, and until now the staff simmed as
// a plain two-hander: its stats counted and its legendary did nothing at all.
//
// The item carries two effects and only one of them matters here:
//
//   item_effect 20075  spell 101056  type 1 (on equip)  Wrath of Tarecgosa
//   item_effect 20076  spell 101641  type 0 (on use)    Tarecgosa's Visage
//
// The second is the cosmetic transform. The first is the legendary, and the
// engine's own description of it is exact:
//
//   "When you deal damage, you have a chance to gain the Wrath of Tarecgosa,
//    duplicating the harmful spell."
//
// WHAT THE DATA GIVES, AND WHAT IT DOES NOT.
//
// The spell row carries the proc FLAGS - Generic Hostile Spell, Magic Hostile
// Spell, Periodic - an internal cooldown of 0.01 seconds, and the attribute
// "Only Proc From Class Abilities". So WHAT can proc it is data rather than a
// guess: a class spell that deals damage, including a periodic tick, and not an
// auto-attack.
//
// It does NOT carry a rate. `Proc Chance: 100%` in the spell query is the
// absence of a chance rather than a certainty, there is no real-PPM row, and the
// ItemEffect row is id/spell/item/index/type and a cooldown and no more - the
// same hole the chance-on-hit weapons have, documented above
// `chance_on_hit_from_ppm`.
//
// **THE RATE IS MEASURED**, from the author's own log rather than assumed. It shipped
// at an assumed 10.5% because no log on the machine carried a single Tarecgosa
// event; he then went and made one - "combatlog done for my 35 lock with the
// legendary staff, go see it" - and `audits/2026-09-12-tarecgosa-in-log.py`
// reads it:
//
//   18 procs / 211 eligible hits = 8.53%   (95% Wilson interval 5.46% to 13.08%)
//
// So 0.0853 it is. Two honest caveats travel with that number. It is ONE dummy
// session, and the interval is wide enough to contain the old guess. And it is
// one character: the driver carries no per-spec data, so whether an Affliction
// warlock and an Elemental shaman roll the same chance is not something this
// log can answer. More logs narrow it; the option exists so they can, without a
// rebuild:
//
//   bracketsim_dragonwrath_chance=0.0853
//
// Setting it to 0 turns the legendary off and sims the staff as a plain weapon,
// which is what the sim did before this existed.
//
// THE 100% COPY IS PROVEN, separately and much more strongly than the rate.
// Every one of the eighteen procs in that log deals exactly what one of the
// player's own hits dealt in the second and a half around it - Corruption 162
// against a copy of 162, Unstable Affliction 2162 against 2162, Malefic Grasp
// 1142 against 1142 - and they follow periodic ticks as well as casts, which is
// what the driver's Periodic proc flag says. Eighteen of eighteen.
//
// WHAT "DUPLICATING" MEANS HERE. The copy repeats the DAMAGE that just landed:
// the triggering hit's own result, after its own crit and its own multipliers,
// dealt again to the same target as a separate event. `snapshot_flags = 0` and
// the multiplier overrides are what keep it from being scaled a second time -
// the amount arrives already computed. That is right for a direct spell and for
// each periodic tick, and it is an approximation for a cast whose value is not
// in the hit it just dealt: a cast that applies a fresh damage-over-time
// duplicates that cast's direct damage, not the dot it lays down.
//
// The copy cannot proc itself. The driver's attributes do say "Can Proc From
// Procs", but a duplication that duplicates duplicates is an infinite series and
// was never what the item did; `callbacks = false` stops it at one.
namespace dragonwrath
{
struct wrath_of_tarecgosa_t final : public spell_t
{
  wrath_of_tarecgosa_t( player_t* p )
    : spell_t( "wrath_of_tarecgosa", p )
  {
    callbacks  = false;          // a copy never copies itself
    background = proc = true;
    special    = true;
    may_crit   = may_glance = may_miss = false;
    may_dodge  = may_parry = may_block = false;
  }

  void init() override
  {
    spell_t::init();
    // The damage is handed over already computed. Nothing may scale it again.
    snapshot_flags = update_flags = 0;
  }
};

struct dragonwrath_cb_t final : public dbc_proc_callback_t
{
  wrath_of_tarecgosa_t* copy;

  dragonwrath_cb_t( const special_effect_t& effect, wrath_of_tarecgosa_t* c )
    : dbc_proc_callback_t( effect.item, effect ), copy( c )
  {}

  void execute( const spell_data_t*, player_t* target, action_state_t* state ) override
  {
    if ( !state || state->result_amount <= 0 )
      return;

    // "Only Proc From Class Abilities", attribute 415 on the driver: the staff
    // does not copy an auto-attack, a trinket, an enchant proc, or itself.
    action_t* a = state->action;
    if ( !a || a->background || a->type == ACTION_ATTACK )
      return;

    player_t* hit = target ? target : state->target;
    copy->school      = a->get_school();
    copy->base_dd_min = copy->base_dd_max = state->result_amount;
    if ( copy->target != hit )
      copy->target_cache.is_valid = false;
    copy->target = hit;
    copy->execute();
  }
};
}  // namespace dragonwrath

void item::dragonwrath( special_effect_t& effect )
{
  using namespace dragonwrath;

  effect.name_str = "wrath_of_tarecgosa";
  // Read from the driver rather than stated here: spell 101056's own proc flags
  // are Generic Hostile Spell, Magic Hostile Spell and Periodic.
  effect.proc_flags_  = effect.driver()->proc_flags();
  effect.proc_flags2_ = PF2_ALL_HIT;
  effect.ppm_         = 0;
  effect.rppm_scale_  = RPPM_NONE;
  effect.proc_chance_ = effect.player->bracketsim.dragonwrath_chance;
  effect.cooldown_    = timespan_t::zero();

  if ( effect.proc_chance_ <= 0 )
    return;

  // One callback per player. There is no buff to use as the marker the way
  // `already_built` does, so the copy action is the marker: if it exists, this
  // initializer has already run and a second callback would double the rate.
  if ( effect.player->find_action( "wrath_of_tarecgosa" ) )
    return;

  new dragonwrath_cb_t( effect, new wrath_of_tarecgosa_t( effect.player ) );
}


// Eskhandar's Right Claw, item 18203.
//
//   22640  Eskhandar's Rage, ItemEffect type 2 (chance on hit), a five second
//          Haste buff, flagged "Scales with Casting Item's Level"
//
// Same shape as the Jackhammer and it was simply never registered, so the item
// equipped, its tooltip read correctly, and nothing happened. Asked for by the author
// on 10 September 2026.
//
// RATE: wowsims/classic sim/common/item_effects.go:946,
// `CreateWeaponProcAura(EskhandarsRightClaw, "Eskhandar's Right Claw", 1.0, ...)`,
// converted at this weapon's own 2.6 second speed. It was the Jackhammer's
// assumption carried across until 18 September 2026; wowsims agree with it.
void item::eskhandars_right_claw( special_effect_t& effect )
{
  effect.name_str     = "eskhandars_rage";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  effect.proc_chance_ = chance_on_hit_from_ppm( 1.0, 2.6 );
  effect.ppm_         = 0;
  /* the hand rule now lives in chance_on_hit_cb_t, which also lets abilities roll */

  if ( already_built( effect ) )
    return;

  auto buff = make_buff<stat_buff_t>( effect.player, effect.name_str, effect.driver(), effect.item );
  buff->set_chance( 1.0 );
  effect.custom_buff = buff;

  // OWN HAND (14 Nov 2026, the author: "is it auto attacks or abilities that trigger a OH attack ... that needs challenging and
  // proof"). The 12 Oct either-hand rule came from a Havoc dummy log whose gear was unknown (33 procs / 758 hits of both
  // hands), so it could not tell the hands apart. Logs with the gear known, hands split by swing size (the off hand hits
  // for about half): the author's raw raid logs, Claw in the main hand: 31 procs from 627 isolated main-hand swings (4.9%) and
  // 7 from 746 off-hand swings (0.9%, mostly misread main-hand swings). Uploaded raids, 7 players with the Claw in the OFF
  // hand: 51 / 1,974 off-hand swings, 14 / 1,227 main-hand swings, and 0 from 404 Sinister Strikes, 153 Tiger Palms, 106
  // Dispatches and every other main-hand ability (either hand would give ~17 from the Sinister Strikes alone). So its own
  // hand's hits only (the default hand rule), at the same 4.33% a hit.
  chance_on_hit( effect );
  main_hand_poison_rolls( effect, buff, effect.proc_chance_ );  // 14 Nov evening, see chance_on_hit_cb_t
}

/*
 * LANDSLIDE (enchant 4099, buff 74245) ON A DEMON HUNTER - 12 Oct 2026, the Havoc log in chance_on_hit_cb_t (Landslide
 * main hand, Gale-Force off hand - the author). 45 procs. Its OWN HAND only: 0 procs from 92 off-hand ability hits with no other
 * hit within 40 ms, 17 from 225 such main-hand hits. Demon Blades rolls it too, as poison hits do for a rogue
 * (sc_rogue.cpp): with Demon Blades the 796 main-hand rolls read 5.65%, and the swing timestamps (a swing and its Demon
 * Blades) procced it 17 times from 207 - two rolls each; one roll would give ~10. The generic 1 PPM enchant (weapon proc)
 * rolled only main-hand auto attacks, Chaos Strike and Annihilation here: ~17 procs. 5.65% at 2.6 sec = 1.30 PPM, old style.
 * Every other class keeps the generic "1PPM": this runs from the generic builder (initialize_special_effect_2), in place of
 * its plain callback, for a Demon Hunter only. The effect keeps everything the generic path parsed (buff, name, stat).
 */
void item::landslide_dh( special_effect_t& effect, double ppm )
{
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  const weapon_t* w   = effect.item ? effect.item->weapon() : nullptr;
  const double speed  = ( w && w->swing_time > timespan_t::zero() ) ? w->swing_time.total_seconds() : 2.6;
  effect.proc_chance_ = chance_on_hit_from_ppm( ppm, speed );
  effect.ppm_         = 0;

  auto cb = static_cast<chance_on_hit_cb_t*>( chance_on_hit( effect ) );
  cb->demon_blades = true;
}

/*
 * BRYNTROLL, THE BONE ARBITER (50415 / heroic 50709): "Chance on hit to steal N life from target enemy" - Drain Life
 * 71838 / 71839, a type-2 (chance on hit) item effect with no driver, so it never ran (item.cpp is_restored_chance_on_hit
 * now lists it). 13 Oct 2026, a level 30 Fury dummy log (the author; Bryntroll in both hands, 60.8 s): 60 Drain Life hits of
 * ~62 from 302 landed weapon hits. wowsims/wotlk has 2 PPM on its own hand's hits, which gives ~36 here; both weapons
 * rolling every hit gives ~68 - so EITHER HAND (SUPERSEDED 14 Nov 2026: own hand, 2 PPM - below): 60 / 604 rolls = 9.9%
 * (1.65 PPM at 3.6 sec). One action, one callback per weapon.
 */
void item::bryntroll( special_effect_t& effect )
{
  effect.name_str     = "bryntroll_drain_life";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  const weapon_t* w   = effect.item ? effect.item->weapon() : nullptr;
  const double speed  = ( w && w->swing_time > timespan_t::zero() ) ? w->swing_time.total_seconds() : 3.6;
  // OWN HAND, 2 PPM (14 Nov 2026, the author: "needs to be proven not assumed"). Two level 30 Fury raiders with heroic
  // Bryntroll in the main hand and another weapon in the off hand (WarcraftLogs ARx4ThB2JGD9KLXv, gear per fight): 0 Drain
  // Lifes after 144 off-hand hits (spell-id hands, no main-hand hit within 20 ms) vs 43 after 253 main-hand ones; 197 Drain
  // Lifes / 1,622 main-hand landed hits = 12.1% = 2 PPM at 3.6 sec (wowsims/wotlk's rate). The 13 Oct both-hands dummy
  // (gear not in the log) is not used.
  effect.proc_chance_ = chance_on_hit_from_ppm( 2.0, speed );
  effect.ppm_         = 0;

  action_t* a = effect.player->find_action( effect.name_str );
  if ( !a )
    a = create_proc_action<generic_proc_t>( effect.name_str, effect, effect.driver() );
  effect.execute_action = a;

  chance_on_hit( effect );
}

// Shadowmourne, item 49623.
//
// Chance on hit to gain a Soul Fragment. Ten of them release into Chaos Bane.
//
//   71903  driver, ItemEffect CHANCE_ON_HIT
//   71905  Soul Fragment, +12 Strength each, stacking to 10, one minute
//   73422  Chaos Bane, +107 Strength for ten seconds
//
// Both buff spells survive in the Midnight client as EMPTY SHELLS: the effect
// rows are there with the right type (Apply Aura: Mod Stat) but base value
// ZERO, in this build and in every archive on this machine. A stat_buff_t built
// from that spell grants nothing at all, which is why the item measured exactly
// zero before this.
//
// The amounts below therefore come from the spell pages, which is the source
// this project uses for a value the client no longer carries:
//   https://www.wowhead.com/spell=71905/soul-fragment   "granting 12 strength each"
//   https://www.wowhead.com/spell=73422/chaos-bane      "granting 107 strength for 10 sec"
// Both are flagged "Scales with item level" in game; these are the values at
// the level the spell renders at, and they are NOT rescaled here. Anything that
// wants item-level scaling has to measure it first.
namespace shadowmourne
{
/*
 * THE CLIENT DOES CARRY THESE VALUES, and it scales them by level.
 *
 * The note above says both buff spells are "empty shells" with base value zero.
 * That is half true and the half that was missed matters: the BASE value is
 * zero, but each effect has a scaling coefficient and a SCALED value, which
 * `spell_query` prints and `effectN().average()` resolves for the actual
 * character:
 *
 *     71905 Soul Fragment   Base 0 | Scaled  12.19049  (coefficient 0.093) Str
 *     73422 Chaos Bane      Base 0 | Scaled 113.3846   (coefficient 0.865) Str
 *     71904 Chaos Bane dmg  Base 0 | Scaled 751.79 - 830.93 (coeff 6.192) Shadow
 *
 * Hard-coding 12 and 107 froze this item at one character level, which is
 * exactly the fault that made Nibelung's Val'kyr wrong at every bracket below
 * 80: a flat number is fine where it was measured and wrong everywhere else.
 * These are now read from the spell, so a level-30 Shadowmourne is worth what a
 * level-30 Shadowmourne is worth.
 *
 * The constants stay as a FALLBACK only, for the case where the client really
 * has dropped the row.
 */
static constexpr double SOUL_FRAGMENT_STRENGTH = 12.0;
static constexpr double CHAOS_BANE_STRENGTH    = 107.0;
static constexpr int    FRAGMENTS_TO_RELEASE   = 10;

/*
 * CHAOS BANE ALSO EXPLODES, and this port never implemented it.
 *
 *   71904  "Deals $s1 Shadow damage, split between all enemy targets within
 *           $a1 yards of the impact crater."  Radius 15 yards.
 *
 * the author, 19 September 2026: *"Shadowmourne chaos bane explosion is so minor in
 * damage it would never change any gear in anyway, so I wouldn't even say that
 * invalidates anything"* - and he is almost certainly right about the gear. It
 * is implemented anyway because "too small to matter" is a claim, and an
 * unimplemented effect cannot be measured to check it.
 *
 * wowsims roll `sim.Roll(1900, 2100) / numTargets` with `OutcomeMagicHit`
 * (`sim/common/wotlk/shadowmourne.go`), commented "probably has a very low crit
 * rate". Those are Wrath-era level-80 numbers; the client's own scaled range is
 * used here instead, for the same reason as the strength values above. The
 * SHAPE is theirs: a roll inside a range, split across targets, no crit.
 */
struct chaos_bane_damage_t final : public spell_t
{
  chaos_bane_damage_t( player_t* p, const spell_data_t* s, const item_t* it )
    : spell_t( "chaos_bane", p, s )
  {
    background = true;
    may_crit   = false;     // wowsims: "probably has a very low crit rate"
    may_miss   = false;
    school     = SCHOOL_SHADOW;
    aoe        = -1;        // everything inside the fifteen yard crater
    // "split between all enemy targets" - one pool divided, not a full hit each.
    split_aoe_damage = true;
    /*
     * SCALED BY THE ITEM, NOT THE PLAYER.
     *
     * the author's tooltip for a level-30 character holding an item level 47
     * Shadowmourne reads "dealing 58 Shadow damage split between all enemies
     * within 15 yards and granting 15 Strength for 10 sec", and his combat log
     * shows the crater landing for 56. Scaling by PLAYER level gave 28.68 -
     * almost exactly half - so this effect follows the weapon's item level, as
     * the original comment in this file said all along ("flagged Scales with
     * item level in game").
     */
    if ( s->ok() )
    {
      /*
       * `min()`/`max()` both returned the average for this effect's scaling
       * class, so the spell's own spread (`delta=0.1`, a range of 751.79-830.93
       * at full scale) was being thrown away and every crater landed for exactly
       * the same number. Build the range from the average and the delta instead.
       */
      /*
       * AND A MEASURED CORRECTION, anchored on the author's own tooltip.
       *
       * The two STRENGTH values come out of the client exactly right once scaled
       * by item level - 1 per fragment and 15 for Chaos Bane at item level 47,
       * matching his tooltip to the digit. This damage effect does not: the same
       * machinery gives a mean of 45.8 where the tooltip says 58. Its scaling
       * class is "Replace Secondary (-9)", which is not the class the strength
       * effects use, so the discrepancy sits in that one path.
       *
       * His combat log's single crater landed for 56, which is inside the
       * spell's own +/-5% spread around 58 (55.1 - 60.9) - so 58 is the mean and
       * 56 was one roll, and the two sources agree.
       *
       * 58 / 45.8 = 1.2664. This is the same kind of measured correction as
       * TENTACLE_TICK_DAMAGE above, and it carries the same warning: it is
       * anchored at ITEM LEVEL 47 on a LEVEL 30 character, and a second tooltip
       * at another item level would either confirm it or replace it with a real
       * scaling term. The effect is 0.087% of a blood death knight's damage, so
       * being anchored at one point costs very little either way.
       */
      static constexpr double CRATER_CALIBRATION = 1.2664;
      const double avg = ( it ? s->effectN( 1 ).average( it ) : s->effectN( 1 ).average( p ) )
        * CRATER_CALIBRATION;
      const double d   = ( it ? s->effectN( 1 ).delta( it ) : s->effectN( 1 ).delta( p ) )
        * CRATER_CALIBRATION;
      base_dd_min = d > 0 ? avg - d / 2 : avg;
      base_dd_max = d > 0 ? avg + d / 2 : avg;
    }
    spell_power_mod.direct = 0.0;
    attack_power_mod.direct = 0.0;
  }
};

// Derives from chance_on_hit_cb_t rather than from dbc_proc_callback_t, so it
// inherits the hand rule AND the ability rolls. Before this it was one of the
// eight drivers that only ever rolled on auto attacks - and Shadowmourne is the
// item that proves abilities roll, with 1,224 procs against 1,213 white swings
// in the author's Naxxramas log.
struct shadowmourne_cb_t final : public chance_on_hit_cb_t
{
  buff_t* fragments;
  buff_t* chaos_bane;
  action_t* burst;

  shadowmourne_cb_t( const special_effect_t& effect, buff_t* f, buff_t* c, action_t* b )
    : chance_on_hit_cb_t( effect ), fragments( f ), chaos_bane( c ), burst( b )
  {
    /*
     * NO HAND RULE (8 October 2026). Shadowmourne is not a weapon "chance on hit"
     * but a passive aura, 71903, with White Melee + Yellow Melee proc flags: every
     * landed melee hit rolls it, off-hand ones included. the author's level 30 Fury log
     * (Shadowmourne main hand, Bonereaver's Edge off hand, a dummy): 54 fragments
     * from 70 hits made while Chaos Bane was down, 31 of them main-hand hits - more
     * fragments than main-hand hits, so the off hand rolls it too.
     */
    hand = nullptr;
    weapon_rule = false;
  }

  void execute( const spell_data_t*, player_t*, action_state_t* state ) override
  {
    /*
     * NO FRAGMENTS WHILE CHAOS BANE IS UP. wowsims return early from the hit
     * handler when the Chaos Bane aura is active (`if chaosBaneAura.IsActive()
     * { return }`), so the ten seconds of the buff are not also spent rebuilding
     * the next stack. This port used to keep collecting through it, which
     * reaches the next release about ten seconds early every cycle.
     */
    if ( chaos_bane->check() )
      return;

    fragments->trigger();

    // The tenth fragment is consumed along with the other nine, so the stack
    // empties rather than sitting at maximum.
    if ( fragments->check() >= FRAGMENTS_TO_RELEASE )
    {
      fragments->expire();
      chaos_bane->trigger();
      // ... and the release leaves a crater.
      if ( burst && state && state->target )
        burst->execute_on_target( state->target );
    }
  }
};
}  // namespace shadowmourne

void item::shadowmourne( special_effect_t& effect )
{
  using namespace shadowmourne;

  effect.name_str     = "shadowmourne";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  // Chance on hit, not real PPM - see the note above chance_on_hit_from_ppm.
  // This is the item the log proves it on: two Soul Fragments in one
  // millisecond off a two-target Blood Boil, which real PPM cannot do. It also
  // matters more here than anywhere else, because the fragments STACK: hitting
  // more things does not just proc more often, it reaches the tenth fragment
  // and releases Chaos Bane sooner.
  //
  /*
   * THE RATE IS MEASURED, and the old 2.0 had no source at all.
   *
   * the author's Naxxramas combat log, a test character, a level 30 Blood death knight
   * wearing Shadowmourne (audits/2026-09-18-chance-on-hit-rate-from-combatlog.py
   * and 2026-09-18-what-rolls-a-chance-on-hit.py):
   *
   *     1,224 Soul Fragments
   *     1,213 white swings
   *     1,215 physical ability hits (Heart Strike, Death Strike, Marrowrend)
   *       430 Blood Boil hits (shadow school, melee range)
   *     1,821 Death and Decay ticks - a ground effect, not a melee attack
   *
   * Procs EXCEED white swings, which is by itself proof that abilities roll it
   * and the reason chance_on_hit_cb_t exists.
   *
   * The rate depends on which of those count as opportunities:
   *     white + weapon strikes            1,224 / 2,428 = 0.504 per hit
   *     white + weapon strikes + Blood Boil  1,224 / 2,858 = 0.428 per hit
   *
   * The lower of the two is taken. If Blood Boil turns out not to roll it, this
   * under-values Shadowmourne rather than over-values an item that is already
   * winning a weapon slot at bracket 30.
   *
   * 0.42 per hit on a 3.6 second two-hander is 7.0 PPM.
   *
   * WOWSIMS DISAGREE, and are not followed here. `sim/common/wotlk/shadowmourne.go`
   * uses 12 PPM, citing Elitist Jerks testing ("~12 ppm, ~75% for 3.7 speed")
   * and a 2,000-swing dummy test at ~80%. Both are Wrath-era measurements at
   * level 80 on the unsquished item. This log is the live game at the bracket
   * being simulated, so it wins - but the gap is large enough to be worth
   * re-measuring if a second character ever wears one.
   *
   * RE-MEASURED 8 October 2026, and wowsims were right. The 0.42 above divided
   * by EVERY hit, including the hits made while Chaos Bane is up - and no
   * fragment can be gained then (see execute). Counting only the hits that
   * could have rolled it:
   *
   *     a test character, the same Blood logs (Naxxramas, 3 files, 7 Oct re-run):
   *         2,987 fragments / 3,438 swings + weapon strikes = 0.87 per hit
   *         2,987 / 4,502 with Blood Boil                    = 0.66 per hit
   *         0 fragments from 3,280 hits made while Chaos Bane was up
   *     a test character, level 30 Fury, dummy (WoWCombatLog-100726_234457):
   *         54 fragments / 70 hits (both hands)               = 0.77 per hit
   *         0 fragments from 297 hits made while Chaos Bane was up
   *
   * wowsims' 12 PPM at the 3.7 second speed is 0.74 per hit, inside both. With
   * 0.42 a level 30 Fury warrior held Chaos Bane 46% of the fight; the log
   * shows about 90%.
   */
  effect.proc_chance_ = chance_on_hit_from_ppm( 12.0, 3.7 );
  effect.ppm_         = 0;
  /* the hand rule now lives in chance_on_hit_cb_t, which also lets abilities roll */

  /* Read the per-level value; fall back to the page value only if the row is
   * genuinely gone. `average()` returns 0 for a missing or zeroed effect, which
   * is how "the client dropped it" is told apart from "the client scales it". */
  const spell_data_t* frag_spell = effect.player->find_spell( 71905 );
  const spell_data_t* bane_spell = effect.player->find_spell( 73422 );
  /*
   * SCALED BY THE ITEM. the author's tooltip, level-30 character, item level 47
   * Shadowmourne: "granting you 1 Strength ... Chaos Bane, dealing 58 Shadow
   * damage ... and granting 15 Strength for 10 sec". Player-level scaling gave
   * 1 and 11; the fragment matched and Chaos Bane did not, which is the tell
   * that these read the weapon's item level - exactly what the original comment
   * in this file said and what hard-coding then threw away.
   */
  const double frag_str = frag_spell->ok() && effect.item && frag_spell->effectN( 1 ).average( effect.item ) > 0
    ? frag_spell->effectN( 1 ).average( effect.item ) : SOUL_FRAGMENT_STRENGTH;
  const double bane_str = bane_spell->ok() && effect.item && bane_spell->effectN( 1 ).average( effect.item ) > 0
    ? bane_spell->effectN( 1 ).average( effect.item ) : CHAOS_BANE_STRENGTH;

  auto* fragments = make_buff<stat_buff_t>( effect.player, "soul_fragment", frag_spell );
  fragments->add_stat( STAT_STRENGTH, frag_str );
  fragments->set_max_stack( FRAGMENTS_TO_RELEASE );
  fragments->set_chance( 1.0 );

  auto* chaos_bane = make_buff<stat_buff_t>( effect.player, "chaos_bane", bane_spell );
  chaos_bane->add_stat( STAT_STRENGTH, bane_str );
  chaos_bane->set_chance( 1.0 );

  auto* burst = new chaos_bane_damage_t( effect.player, effect.player->find_spell( 71904 ), effect.item );

  // chance_on_hit_cb_t's own constructor does not run chance_on_hit(), so the
  // flag is cleared here for the same reason: leaving it set re-applies the
  // strict gate inside dbc_proc_callback_t and drops every ability again.
  effect.weapon_proc = false;
  effect.proc_flags_ |= PF_MAGIC_SPELL;  // Blood Boil, Death's Caress - see lands_as_melee_hit
  listen_for_bleed_landings( effect, new shadowmourne_cb_t( effect, fragments, chaos_bane, burst ) );
}

// Nibelung, item 49992 (normal) and 50648 (heroic).
//
//   71845 / 71846  driver: harmful spells, 2% chance, 250ms cooldown
//   71844 / 71843  Summon Val'kyr, thirty seconds
//   71842          the Val'kyr's Smite, 619 Holy damage, 1.5s cooldown, cannot miss
//
// The item's own tooltip is the source for the proc:
//   https://www.wowhead.com/item=49992/nibelung
//   "Your harmful spells have a chance to cause you to summon a Val'kyr to
//    fight by your side for 30 sec. (Proc chance: 2%, 250ms cooldown)"
//
// Spell 71842 is not in this client's data at all - the Val'kyr is an NPC
// ability and Blizzard dropped it - so the damage is taken from its spell page
// and stated here rather than read from a spell that no longer exists:
//   https://www.wowhead.com/spell=71842/smite  "dealing 619 Holy damage"
//
// WOWSIMS WROTE A WHOLE FILE FOR THIS ONE, and its structure is worth copying.
// `sim/common/wotlk/nibelung.go` agrees with this port on the 2% chance, the
// 250ms internal cooldown, the 30 second Val'kyr and the pet inheriting NOTHING
// from its owner. It disagrees on three things, and the author, 18 September 2026:
// *"damage we keep ours, but copy theirs for proc logic crits etc as that's
// never changed"*.
//
//   DAMAGE      theirs is a Wrath-era 1591-1785 (1804-2022 heroic); ours is what
//               Wowhead reports for spell 71842 TODAY, 619. The squish is the
//               difference and every other item here is squished, so ours stays.
//
//   IT CRITS    `spell.CalcDamage(..., spell.OutcomeMagicCrit)`. This port had
//               `may_crit = false` because the spell page says the Smite cannot
//               MISS - and cannot miss is not cannot crit. That conflation was
//               costing Nibelung its whole crit rate, on an item already worth
//               23.8% of a level 60 Affliction warlock's damage.
//
//   CAST RATE   theirs is a 1950ms GCD, commented "about 16 instant-casts per
//               30s with some time left-over". This port used the spell's own
//               1.5s cooldown, which gives 20 casts - 25% more Smites than the
//               game produces. Theirs is measured against the real thing.
//
namespace nibelung
{
/*
 * MEASURED FROM TWO REAL LEVEL-30 COMBAT LOGS, 19 September 2026.
 *
 * Every number below used to come from Wowhead's page for spell 71842 (a flat
 * 619, no range) and from wowsims' cast cadence (1950ms). The spell is not in
 * this client's data, so neither could be checked - until the author produced logs.
 *
 *   A. Warcraft Logs, level 30 SHADOW PRIEST, Bael'Gar, 363.5s, 32 Smites
 *      damage 951 - 1058, mean 1015.3, ZERO crits in 32
 *      median gap between Smites 1.62s
 *
 *   B. Local combat log, level 30 BALANCE DRUID, target dummy, 15 Smites
 *      damage 1446 - 1617, mean 1529.1, ZERO crits in 15
 *
 * Backing our own multipliers out of each gives the base independently:
 *
 *      priest: 1015.3 / (1.101768 vers * 1.0609 target)           = 868.6
 *      druid:  1529.1 / (1.08468 vers * 1.52 guardian * 1.0609)   = 874.2
 *
 * They agree to 0.6%, from different specs, different content and different
 * multipliers - so 871 is measured, not asserted. That agreement also PROVES
 * the 1.52 guardian multiplier is real: the druid really does hit 1.5x harder,
 * exactly as this engine already modelled, so it is not a leak to remove.
 *
 * The observed spread is +/-5.6% around the mean in both logs, so the Smite has
 * a damage RANGE, which a single flat number cannot produce.
 *
 * ZERO CRITS IN 47 OBSERVATIONS. At the priest's 14.2% crit that is p = 0.0008.
 * `may_crit = true` was wrong; the earlier reasoning (wowsims roll it through
 * OutcomeMagicCrit) is beaten by measurement.
 */
/*
 * THESE ARE LEVEL-30 VALUES AND NOTHING ELSE.
 *
 * Both of the author's logs are level-30 characters:
 *
 *   Warcraft Logs, level 30 shadow priest, 32 Smites: 951-1058, mean 1015.3
 *   local log,     level 30 balance druid, 15 Smites: 1446-1617, mean 1529.1
 *
 * Backing our own multipliers out of each gives 868.6 and 874.2 - agreement to
 * 0.6% from two different classes - so 823-920 is a MEASURED level-30 range.
 *
 * IT IS NOT SCALED TO OTHER BRACKETS, and it must not be guessed into one.
 * Spell 71842 is not in this client, so the engine cannot scale it, and I tried
 * to bridge that by multiplying the level-30 measurement by
 * `dbc.spell_scaling()` for the owner's class - a table belonging to a different
 * spell entirely. That is inventing a curve and calling it data. the author stopped it:
 * *"Where are you getting these values from, what are you smoking...... I can
 * easily get this for you ingame"*. He is right on both counts, and it did not
 * even work: the multiplier resolved to 1.0 and every bracket read 952.9.
 *
 * THE AUTHOR'S DECISION, 20 September 2026: *"we will keep the level 30 Nibelung values
 * for all brackets since it doesn't scale"*. So the flat constant is now the
 * INTENDED behaviour at every bracket, not a gap waiting to be filled.
 *
 * The one piece of evidence that points the other way is kept here rather than
 * dropped, because it is the reason the question came up at all: Wowhead's flag
 * list for spell 71842 includes "Spell damage depends on caster level", and npc
 * 38392's ability is listed as *Smite, Rank 12*. That is a rank from the high
 * seventies, which would make 619 an at-level-80 number. Against that, the author plays
 * this content and says it does not scale, and the measurement that exists - two
 * level-30 logs agreeing to 0.6% - is the only thing anyone has actually taken.
 *
 * If a Nibelung log from a higher-level character ever turns up, comparing one
 * Smite against 823-920 settles it in a minute. Until then this is a decision,
 * not an oversight.
 */
static constexpr double SMITE_MIN      = 823.0;
static constexpr double SMITE_MAX      = 920.0;
// THE SMITE RATE DEPENDS ON THE OWNER (20 Oct 2026, three level-30 dummy logs).
//   Devastation (321s): a whole Val'kyr life of 16 Smites, one every 2.0s, no
//     pauses (202.4s -> 232.4s) - SMITE_CD 2.0s, about 15-16 per Val'kyr. (The old
//     1.62s was the median gap in a Shadow Priest raid log, a little fast.)
//   Augmentation (311s, 309s): 64 Smites from 392 harmful casts - at the 2% proc
//     chance 7.8 Val'kyr, about 8 Smites each, with 5-13s pauses inside each life.
//     An Aug spends much of the fight targeting allies (Prescience, Blistering
//     Scales, ...) and the Val'kyr attacks only its owner's enemy target, so it
//     idles - SMITE_CD_AUGMENTATION 3.75s, 30s / 3.75s = 8 per Val'kyr.
// Per-Smite damage and the 2% proc chance matched all three logs and are unchanged.
static constexpr timespan_t SMITE_CD   = timespan_t::from_millis( 2000 );
static constexpr timespan_t SMITE_CD_AUGMENTATION = timespan_t::from_millis( 3750 );
static constexpr timespan_t VALKYR_TIME = timespan_t::from_seconds( 30 );

struct valkyr_smite_t final : public spell_t
{
  valkyr_smite_t( pet_t* p ) : spell_t( "smite", p )
  {
    school               = SCHOOL_HOLY;
    base_dd_min          = SMITE_MIN;
    base_dd_max          = SMITE_MAX;
    cooldown->duration   = p->owner && p->owner->specialization() == EVOKER_AUGMENTATION ? SMITE_CD_AUGMENTATION
                                                                                         : SMITE_CD;
    base_execute_time    = 0_ms;
    // Cannot MISS - that is what the spell page says, and it is all it says.
    may_miss = false;
    // And it does not crit: 47 logged Smites across two characters, no crits.
    may_crit = false;
    // It inherits no spell power; the damage is flat plus the owner's
    // versatility and guardian multipliers, which is what the logs show.
    spell_power_mod.direct = 0.0;
    background = false;
  }
};

struct valkyr_pet_t final : public pet_t
{
  valkyr_pet_t( player_t* owner ) : pet_t( owner->sim, owner, "valkyr_battle_maiden", true, true )
  {
    npc_id = 38392;
  }

  action_t* create_action( util::string_view name, util::string_view options ) override
  {
    if ( name == "smite" )
      return new valkyr_smite_t( this );
    return pet_t::create_action( name, options );
  }

  void init_action_list() override
  {
    pet_t::init_action_list();
    if ( action_list_str.empty() )
      get_action_priority_list( "default" )->add_action( "smite" );
  }

  resource_e primary_resource() const override
  { return RESOURCE_MANA; }
};

struct nibelung_cb_t final : public dbc_proc_callback_t
{
  spawner::pet_spawner_t<valkyr_pet_t> spawner;

  nibelung_cb_t( const special_effect_t& effect )
    : dbc_proc_callback_t( effect.item, effect ),
      spawner( "valkyr_battle_maiden", effect.player,
               []( player_t* owner ) { return new valkyr_pet_t( owner ); } )
  {
    spawner.set_default_duration( VALKYR_TIME );
  }

  void execute( const spell_data_t*, player_t*, action_state_t* ) override
  { spawner.spawn(); }
};
}  // namespace nibelung

void item::nibelung( special_effect_t& effect )
{
  using namespace nibelung;

  effect.name_str      = "nibelung";
  /*
   * HARMFUL SPELL CASTS, NOT HITS AND NOT TICKS.
   *
   * This read `PF_MAGIC_SPELL | PF_PERIODIC` with `PF2_ALL_HIT`, so every DoT
   * tick rolled for a proc. On a level 60 Affliction warlock that is not a
   * detail - traced over 300 seconds, the 2,091 proc attempts were:
   *
   *     Haunt 307, Corruption 270, Agony 268, Unstable Affliction 257,
   *     Malefic Grasp 117, ... and Shadow Bolt only 102
   *
   * Ticks outnumbered casts about ten to one, and Nibelung came out worth 23.8%
   * of the character's damage on an item level 47 staff.
   *
   * wowsims register it as `Callback: core.CallbackOnCastComplete` with
   * `Harmful: true` (sim/common/wotlk/nibelung.go), which is a CAST trigger, and
   * the item's own tooltip agrees: "Your harmful SPELLS have a chance to cause
   * you to summon a Val'kyr". the author, 18 September 2026: *"copy theirs for proc
   * logic crits etc as that's never changed"*.
   */
  effect.proc_flags_   = PF_MAGIC_SPELL;
  effect.proc_flags2_  = PF2_ALL_CAST;
  effect.proc_chance_  = 0.02;
  effect.cooldown_     = timespan_t::from_millis( 250 );

  new nibelung_cb_t( effect );
}

// ===========================================================================
// DISLODGED FOREIGN OBJECT, items 50348 (heroic) and 50353 (normal).
//
//   71602 / 71645  driver, 10% on harmful spells, 45s internal cooldown
//   71601 / 71644  Surge of Power - TWENTY SECONDS, ticks the below every 2s
//   71600 / 71643  Surging Power - the per-stack spell power
//
// The registration used to be `register_special_effect( 71602, "71600Trigger" )`,
// which triggers the per-stack aura DIRECTLY and never touches 71601. Two things
// go wrong at once, and they compound:
//
//   - 71600's own duration in this client is `Aura (infinite)`, because the real
//     duration lives on 71601. So each stack, once gained, NEVER EXPIRES.
//   - only ONE stack is gained per proc, instead of one every 2 seconds for 20
//     seconds.
//
// Traced on a level-30 shadow priest over 300s: six procs, six stacks, spell
// power climbing 261 -> 268 -> 275 -> 282 -> 289 -> 296 -> 303 and staying
// there. Worth +21 average spell power where the real item is worth about +15.
//
// the author asked three times why this trinket kept winning its slot. It was measured
// twice and reported as a DEAD proc both times, because a buff that never
// expires reports no uptime and so never appears in the buff summary the audit
// was reading. He rejected that on logic alone - *"if the proc was never firing
// then how did it come back as BIS... logically it would come back worse"* - and
// he was right.
//
// The description is explicit about the real shape:
//   "Increases spell power by $71600s1 and an additional $71600s1 every
//    $71601t1 sec. Lasts $71601d."
//
// So: one stack on proc, another every 2 seconds, the whole thing lasting 20
// seconds and then dropping in one go. Ten stacks at its peak.
struct dfo_cb_t final : public dbc_proc_callback_t
{
  buff_t* stacks;

  dfo_cb_t( const special_effect_t& effect, buff_t* b )
    : dbc_proc_callback_t( effect.item, effect ), stacks( b ) {}

  void execute( const spell_data_t*, player_t*, action_state_t* ) override
  {
    // A fresh proc restarts the window at one stack rather than adding to
    // whatever is left of the old one - the game reapplies 71601, and 71601 is
    // what carries the duration.
    stacks->expire();
    stacks->trigger();
  }
};

/*
 * The other half of the same shape: a window whose stacks are earned by ATTACKING
 * rather than by a timer.
 *
 *   45355 driver  --Proc Trigger-->  45040 Battle Trance (20s)
 *                                      --Proc Trigger ON ATTACK-->  45041 Combat Insight
 *
 * "your melee or ranged attacks will each grant $45041s1 attack power, stacking
 * up to 10 times. Expires after $45040d." So the window is a state, and every
 * swing inside it is a stack. This callback is the swing half; the driver half
 * above opens the window.
 */
struct window_stack_cb_t final : public dbc_proc_callback_t
{
  buff_t* stacks;

  window_stack_cb_t( const special_effect_t& effect, buff_t* b )
    : dbc_proc_callback_t( effect.player, effect ), stacks( b ) {}

  void execute( const spell_data_t*, player_t*, action_state_t* ) override
  {
    // Only inside the window. Outside it a swing grants nothing at all, which is
    // the whole difference between this and a permanently stacking buff.
    if ( stacks->check() )
      stacks->bump( 1 );
  }
};

/*
 * BLACK BRUISE (5 Nov 2026 special-items sweep). The driver (309563, 2 RPPM on melee) grants Necrotic Touch (309566),
 * 10 sec: "Your melee attacks deal an additional X damage as Shadow damage" (309567). It was registered as
 * "309567Trigger" - ONE Shadow hit per proc, about 10 hits a fight (0.05% of damage). Now the proc gives the 10 sec
 * buff and every melee hit while it is up deals the Shadow damage.
 */
void item::black_bruise( special_effect_t& effect )
{
  player_t* p = effect.player;
  // Two Black Bruises are one aura in game (the same spell): the second weapon's procs refresh the first's buff, and
  // the per-hit damage exists once.
  buff_t* shared = buff_t::find( p, "necrotic_touch" );
  auto buff      = shared ? shared : make_buff( p, "necrotic_touch", p->find_spell( 309566 ) );
  effect.custom_buff = buff;
  new dbc_proc_callback_t( p, effect );
  if ( shared )
    return;
  auto damage = create_proc_action<generic_proc_t>( "necrotic_touch", effect, p->find_spell( 309567 ) );

  auto hits          = new special_effect_t( p );
  hits->name_str     = "necrotic_touch_hits";
  hits->type         = SPECIAL_EFFECT_EQUIP;
  hits->source       = SPECIAL_EFFECT_SOURCE_ITEM;
  hits->spell_id     = 309566;
  hits->cooldown_    = 0_ms;
  hits->proc_chance_ = 1.0;
  hits->proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  hits->proc_flags2_ = PF2_ALL_HIT;
  hits->execute_action = damage;
  p->special_effects.push_back( hits );
  auto cb = new dbc_proc_callback_t( p, *hits );
  cb->activate_with_buff( buff );
}

void item::dislodged_foreign_object( special_effect_t& effect )
{
  auto player = effect.player;

  /*
   * THE CHAIN IS driver -> WINDOW -> PER-STACK, not driver -> per-stack.
   *
   *   71645 driver           "Proc Trigger Spell: Surge of Power"  -> 71644
   *   71644 Surge of Power   20s, "Periodic Trigger Spell ... every 2s" -> 71643
   *   71643 Surging Power    the spell power itself
   *
   * So `effect.trigger()` is the WINDOW. Reading it as the per-stack aura (and
   * then looking for the window at id+1, which lands back on the driver) built
   * the buff from a spell that carries no stat at all: it ticked 60 times over
   * 300s and moved spell power by exactly nothing.
   */
  const spell_data_t* window = effect.trigger();
  const spell_data_t* per_stack = window->effectN( 1 ).trigger();
  if ( !per_stack->ok() )
    per_stack = player->find_spell( window->id() - 1 );

  const timespan_t total = window->ok() && window->duration() > 0_ms
    ? window->duration() : timespan_t::from_seconds( 20 );
  const timespan_t tick = window->ok() && window->effectN( 1 ).period() > 0_ms
    ? window->effectN( 1 ).period() : timespan_t::from_seconds( 2 );

  /*
   * TWO WAYS TO EARN A STACK INSIDE THE WINDOW.
   *
   * Dislodged Foreign Object's window carries a PERIODIC trigger - a stack every
   * two seconds, on a timer. Blackened Naaru Sliver's carries an ordinary proc
   * trigger instead: "your melee or ranged attacks will EACH grant $45041s1
   * attack power, stacking up to 10 times. Expires after $45040d."
   *
   * Both were registered the naive way, `"<per-stack id>Trigger"`, which skips
   * the window entirely - and since both per-stack auras are `Aura (infinite)`
   * in this client, both stacked permanently. They are one bug with two shapes.
   */
  const bool byTimer = window->ok() && window->effectN( 1 ).period() > 0_ms;

  /*
   * The STAT and its AMOUNT must come from the framework, not from reading
   * effectN( 1 ) here. The per-stack aura is A_MOD_DAMAGE_DONE with a school
   * mask, not a plain stat aura, and only `initialize_stat_buff()` translates
   * that shape into spell power. Building the buff by hand and calling
   * `add_stat( STAT_SPELL_POWER, effectN( 1 ).average( item ) )` reads a
   * different quantity entirely and gave ~1 spell power per stack instead of ~7.
   *
   * So set what this handler actually knows - the duration and the stack cap,
   * both of which live on the WINDOW spell that the old registration skipped -
   * and let `create_buff()` do the rest.
   */
  effect.duration_  = total;
  // A timer window holds as many stacks as it has ticks. An attack-driven one
  // states its cap on the per-stack aura (or its description); ten is what both
  // of these items say, and it is the value the client carries.
  effect.max_stacks = byTimer ? std::max( 1, as<int>( total / tick ) )
    : std::max( 1, per_stack->max_stacks() > 0 ? as<int>( per_stack->max_stacks() ) : 10 );
  // Build the buff from the PER-STACK aura, which is where the stat lives; the
  // window only supplies the duration and, for a timer, the tick rate.
  effect.trigger_spell_id = per_stack->id();

  // `create_buff()` dispatches on the effect's buff type and does not promise a
  // stat buff - debug_cast'ing its result segfaulted. This one does.
  stat_buff_t* buff = effect.initialize_stat_buff();
  if ( !buff )
  {
    effect.type = SPECIAL_EFFECT_NONE;   // better nothing than a wrong number
    return;
  }
  buff->set_refresh_behavior( buff_refresh_behavior::DURATION );
  if ( byTimer )
  {
    // Stacks arrive on a timer, one every $71601t1 seconds, for as long as the
    // window lasts - and then the whole lot drops together.
    //
    // NO tick callback: buff.cpp runs the callback INSTEAD of bumping when one
    // is set, and also fires it once on application, so supplying one both
    // double-counted the first tick and had to re-implement the bump.
    buff->set_period( tick )->set_tick_behavior( buff_tick_behavior::CLIP );
  }
  else
  {
    // Nothing ticks; the swings do the work. Make sure an inherited period does
    // not quietly add stacks the character never earned.
    buff->set_period( 0_ms )->set_tick_behavior( buff_tick_behavior::NONE );
  }

  effect.name_str = "dislodged_foreign_object";
  if ( byTimer )
  {
    effect.proc_flags_  = PF_MAGIC_SPELL;
    effect.proc_flags2_ = PF2_ALL_CAST;
  }
  // Chance and internal cooldown come from the driver and were already right.
  new dfo_cb_t( effect, buff );

  if ( !byTimer )
  {
    /*
     * The swing half. A second callback, on the character rather than the item,
     * that adds a stack for every melee or ranged hit while the window is open.
     * Its own proc chance is 1: the window is the gate, not another roll.
     */
    auto swings = new special_effect_t( effect.player );
    swings->name_str     = effect.name_str + "_stack";
    swings->type         = SPECIAL_EFFECT_EQUIP;
    swings->source       = SPECIAL_EFFECT_SOURCE_ITEM;
    swings->spell_id     = window->id();
    swings->proc_flags_  = PF_MELEE | PF_MELEE_ABILITY | PF_RANGED | PF_RANGED_ABILITY;
    swings->proc_flags2_ = PF2_ALL_HIT;
    swings->proc_chance_ = 1.0;
    swings->cooldown_    = 0_ms;
    effect.player->special_effects.push_back( swings );
    new window_stack_cb_t( *swings, buff );
  }
}

/*
 * VICTOR'S CALL / VENGEANCE OF THE FORSAKEN (Rising Fury 67738, heroic 67747) and TALISMAN / FETISH OF VOLATILE POWER
 * (Volatile Power 67736, heroic 67744), 13 Nov 2026 (old-expansion item audit; the author: "Ok fix the WOTLK ones approved").
 * The use effect is a 20 sec WINDOW: "Each time you strike an enemy with a melee attack [cast a harmful spell], you gain
 * X attack power [haste]. Stacks up to N times. Entire effect lasts 20 sec." The per-stack auras (Risen Fury 67737 /
 * 67746, 5 stacks; Volatility 67735 / 67743, 8 stacks) are `Aura (infinite)` in this client - the duration lives on the
 * window - and nothing was registered, so the press gave ONE stack that never dropped: a level 30 Outlaw rogue log had
 * stack 1 at 0.8 sec, stack 2 at the second press (121.7 sec), up 99.7% of the fight (the WotLK original: 20%). Now the
 * press opens the window, every qualifying hit inside it adds a stack, and the stacks drop with the window - the
 * Blackened Naaru Sliver shape (window_stack_cb_t), on a use effect.
 */
// A hit inside the window adds a stack (the first one included); the window callback is only active while it is open.
struct window_hit_stack_cb_t final : public dbc_proc_callback_t
{
  buff_t* stacks;
  window_hit_stack_cb_t( const special_effect_t& e, buff_t* b ) : dbc_proc_callback_t( e.player, e ), stacks( b ) {}
  void execute( const spell_data_t*, player_t*, action_state_t* ) override
  {
    stacks->trigger();
  }
};

static void window_of_stacks_on_use( special_effect_t& effect )
{
  player_t* p = effect.player;
  const spell_data_t* window = effect.driver();
  const spell_data_t* per_stack = window->effectN( 1 ).trigger();
  if ( !per_stack->ok() )
  {
    effect.type = SPECIAL_EFFECT_NONE;
    return;
  }
  const bool spells = window->id() == 67736 || window->id() == 67744;  // Volatile Power: harmful spells

  auto stacks = make_buff<stat_buff_t>( p, util::tokenize_fn( per_stack->name_cstr() ), per_stack, effect.item );
  stacks->set_duration( 0_ms );  // the window ends it
  stacks->set_max_stack( std::max( 1, as<int>( per_stack->max_stacks() ) ) );

  auto win = make_buff( p, util::tokenize_fn( window->name_cstr() ) + "_window", window, effect.item );
  win->set_duration( window->duration() > 0_ms ? window->duration() : 20_s );
  win->set_cooldown( 0_ms );
  win->set_quiet( true );
  win->set_stack_change_callback( [ stacks ]( buff_t*, int, int now ) {
    if ( !now )
      stacks->expire();
  } );
  effect.custom_buff = win;

  auto hits          = new special_effect_t( p );
  hits->name_str     = win->name_str + "_stack";
  hits->type         = SPECIAL_EFFECT_EQUIP;
  hits->source       = SPECIAL_EFFECT_SOURCE_ITEM;
  hits->spell_id     = per_stack->id();  // not the window: that id is registered to this function
  hits->proc_flags_  = spells ? PF_MAGIC_SPELL : ( PF_MELEE | PF_MELEE_ABILITY );
  hits->proc_flags2_ = spells ? PF2_CAST_DAMAGE : PF2_ALL_HIT;
  hits->proc_chance_ = 1.0;
  hits->cooldown_    = 0_ms;
  p->special_effects.push_back( hits );
  auto cb = new window_hit_stack_cb_t( *hits, stacks );
  cb->activate_with_buff( win, true );
}

/*
 * REIGN OF THE UNLIVING / REIGN OF THE DEAD (drivers 67712 normal, 67758 heroic), 13 Nov 2026 (same audit, the author
 * approved). "You gain a Mote of Flame each time you cause a non-periodic spell critical strike. When you reach 3 Motes,
 * they will release, firing a Pillar of Flame ... Mote of Flame cannot be gained more often than once every 2 sec." It
 * was registered as "<pillar>Trigger": a Pillar on EVERY harmful spell hit (2 sec cooldown), 25 a minute on a level 30
 * Shadow priest against the WotLK original's 6.1. Now a direct spell CRIT gives a mote (2 sec cooldown, the driver's), and
 * the third mote fires one Pillar and clears them. The mote aura (18350) has no data in this client: a plain counter.
 */
struct reign_of_the_unliving_cb_t final : public dbc_proc_callback_t
{
  buff_t* motes;
  action_t* pillar;
  int needed;
  reign_of_the_unliving_cb_t( const special_effect_t& e, buff_t* m, action_t* a, int n )
    : dbc_proc_callback_t( e.item, e ), motes( m ), pillar( a ), needed( n ) {}
  void execute( const spell_data_t*, player_t* t, action_state_t* ) override
  {
    motes->trigger();
    if ( motes->check() >= needed )
    {
      motes->expire();
      pillar->execute_on_target( t );
    }
  }
};

static void reign_of_the_unliving( special_effect_t& effect )
{
  player_t* p = effect.player;
  const int needed = std::max( 1, as<int>( effect.driver()->effectN( 1 ).base_value() ) );  // 3
  const unsigned pillar_id = effect.spell_id == 67758 ? 67760 : 67714;
  const std::string tag = effect.spell_id == 67758 ? "shard_of_flame" : "mote_of_flame";

  auto motes = make_buff( p, tag, spell_data_t::nil() )->set_max_stack( needed )->set_duration( 0_ms );
  action_t* pillar = p->find_action( tag == "shard_of_flame" ? "pillar_of_flame_heroic" : "pillar_of_flame" );
  if ( !pillar )
    pillar = create_proc_action<generic_proc_t>( tag == "shard_of_flame" ? "pillar_of_flame_heroic" : "pillar_of_flame",
                                                 effect, p->find_spell( pillar_id ) );

  effect.proc_flags_  = PF_MAGIC_SPELL;
  effect.proc_flags2_ = PF2_CRIT;  // direct spell crits only (periodic damage is its own proc type)
  effect.disable_buff();
  new reign_of_the_unliving_cb_t( effect, motes, pillar, needed );
}

/*
 * HELLFIRE CITADEL CLASS TRINKETS (13 Nov 2026; the author: "The hellfire citadel class trinkets still work"). Reaper's Harvest,
 * Seed of Creation, Talisman of the Master Tracker, Tome of Shifting Words, Sacred Draenic Incense, Libram of Vindication,
 * Repudiation of War, Bleeding Hollow Toxin Vessel, Core of the Primal Elements, Fragment of the Dark Star, Worldbreaker's
 * Resolve: one passive per spec (the client loads only the wearer's spec's). Nothing was registered, so all of them were
 * stat sticks. The texts are today's (Legion-era updates: Marrowrend, Run Through -> Dispatch, Shadowstrike...), and every
 * value scales with the trinket's item level ("Scaling Class: Primary Attribute", base 0), so all amounts are
 * effectN( n ).average( item ). The Legion 7.3.5 original codes the same set (class modules, register 1848xx/1849xx).
 *
 *   modifiers (hfc_modifiers): the "Add Percent Modifier" effects, applied to every action / buff the effect lists:
 *     184897 Unholy Coil (Marrowrend damage)          184877 Wildcat Celerity (Tiger's Fury / Berserk duration)
 *     184900 Beastlord (Bestial Wrath duration)       184902 Blackness (Mongoose Bite damage)
 *     184917 Eviscerating Blade (Dispatch damage)     184918 From the Shadows (Shadowstrike damage)
 *     184919 Elemental Bellows (Flame Shock damage + duration)   184920 Furious Winds (Windfury Attack damage)
 *     184922 Epidemic (Agony / Corruption / Unstable Affliction duration and tick time)
 *   184898 Frozen Obliteration   Obliterate deals X% more as Frost
 *   184983 Wandering Plague      disease ticks: X% chance to deal the tick again, split among enemies within 8 yd
 *   184904 Pyrosurge             Fire Blast: X% chance to also cast Flamestrike (Flamestrike 2120 from data)
 *   184905 Shatterlance          Ice Lance cast right after a Frostbolt deals X% more
 *   184908 Furious Sun           Fists of Fury / Blackout Kick / Rising Sun Kick: X% chance of a free Rising Sun Kick
 *   184911 Focus of Vengeance    Crusader Strike (or Templar Strike/Slash, which replace it): +X% damage done for 10 sec, 3 stacks
 *   184915 Mental Fatigue        Mind Flay damage: target takes +X% from Mind spells for 10 sec, 5 stacks
 *   184916 Toxic Mutilator       Mutilate +X% crit chance while Envenom is up
 *   184924 Flamelicked           Incinerate: +X% crit chance of the listed spells on that target, 10 sec, 5 stacks
 *   184925 Tactical Surge        auto attacks: X% chance to reset Colossus Smash
 *   184926 Berserker's Fury      auto attacks: +X% haste for 6 sec, 10 stacks
 * NOT simulated (listed in docs/audit-2026-11-13-old-expansions.md): healing / defensive ones (Stalwart Guardian, Flourish,
 * Eluding Movements, Soothing Breeze, Naaru's Discipline, Complete Healing, Shield Mastery), Longview (target distance),
 * Wild Arcanist (Arcane Power is not in today's kit), Starshards and Swarm of Gul'dan (they cast a class
 * ability for free - class-module work), the Furious Winds +Maelstrom half.
 */
namespace hfc
{
// A hit that copies an amount already computed (X% of a hit, a tick again): no multipliers, no crit, no armor.
struct echo_t : public generic_proc_t
{
  echo_t( const special_effect_t& e, util::string_view n, const spell_data_t* s, school_e sch )
    : generic_proc_t( e, n, s )
  {
    may_crit = callbacks = false;
    background = true;
    base_dd_min = base_dd_max = 0;
    spell_power_mod.direct = attack_power_mod.direct = 0;
    school = sch;
  }
  double composite_da_multiplier( const action_state_t* ) const override { return 1.0; }
  double composite_target_multiplier( player_t* ) const override { return 1.0; }
  double composite_versatility( const action_state_t* ) const override { return 1.0; }
  void hit( player_t* t, double amount )
  {
    base_dd_min = base_dd_max = amount;
    execute_on_target( t );
  }
};

// One callback whose test and action are lambdas - most of these are "on hit of ability X, do Y".
struct cb_t final : public dbc_proc_callback_t
{
  std::function<bool( action_state_t* )> test;
  std::function<void( action_state_t* )> act;
  cb_t( const special_effect_t& e, std::function<bool( action_state_t* )> t, std::function<void( action_state_t* )> a )
    : dbc_proc_callback_t( e.player, e ), test( std::move( t ) ), act( std::move( a ) ) {}
  void trigger( const proc_data_t& d, player_t* t, action_state_t* s, proc_trigger_type_e type ) override
  {
    if ( !s || !s->action || s->action->player != listener || !test( s ) )
      return;
    dbc_proc_callback_t::trigger( d, t, s, type );
  }
  void execute( const spell_data_t*, player_t*, action_state_t* s ) override
  {
    if ( s )
      act( s );
  }
};

static special_effect_t* listener_effect( const special_effect_t& e, util::string_view tag, unsigned flags, unsigned flags2,
                                          double chance )
{
  auto x          = new special_effect_t( e.player );
  x->name_str     = std::string( e.name() ) + "_" + std::string( tag );
  x->type         = SPECIAL_EFFECT_EQUIP;
  x->source       = SPECIAL_EFFECT_SOURCE_ITEM;
  x->item         = e.item;
  x->spell_id     = e.spell_id;
  x->proc_flags_  = flags;
  x->proc_flags2_ = flags2;
  x->proc_chance_ = chance;
  x->cooldown_    = 0_ms;
  e.player->special_effects.push_back( x );
  return x;
}

static bool named( const action_state_t* s, std::initializer_list<const char*> names )
{
  for ( auto n : names )
    if ( s->action->name_str == n )
      return true;
  return false;
}

// Per-target stacking debuff, made on first use.
struct target_stacks_t
{
  player_t* source;
  const spell_data_t* spell;
  std::string name;
  std::unordered_map<player_t*, buff_t*> on;
  buff_t* get( player_t* t )
  {
    auto& b = on[ t ];
    if ( !b )
      b = make_buff( actor_pair_t( t, source ), name, spell );
    return b;
  }
  int stacks( player_t* t ) const
  {
    auto it = on.find( t );
    return it == on.end() || !it->second ? 0 : it->second->check();
  }
};

static double avg( const special_effect_t& e, size_t n )
{
  return e.driver()->effectN( n ).average( e.item );  // in the tooltip's units
}
}  // namespace hfc

// The client loads EVERY spec's passive on the trinket (an Elemental shaman got Furious Winds and Enhancement got
// Elemental Bellows): each applies only for its own spec, as in game ("the effects only show when you login per class").
static bool hfc_spec_ok( special_effect_t& e )
{
  specialization_e want = SPEC_NONE;
  switch ( e.spell_id )
  {
    case 184897: want = DEATH_KNIGHT_BLOOD; break;      case 184898: want = DEATH_KNIGHT_FROST; break;
    case 184983: want = DEATH_KNIGHT_UNHOLY; break;     case 184877: want = DRUID_FERAL; break;
    case 184900: want = HUNTER_BEAST_MASTERY; break;    case 184902: want = HUNTER_SURVIVAL; break;
    case 184904: want = MAGE_FIRE; break;               case 184905: want = MAGE_FROST; break;
    case 184911: want = PALADIN_RETRIBUTION; break;     case 184908: want = MONK_WINDWALKER; break;     case 184915: want = PRIEST_SHADOW; break;
    case 184916: want = ROGUE_ASSASSINATION; break;     case 184917: want = ROGUE_OUTLAW; break;
    case 184918: want = ROGUE_SUBTLETY; break;          case 184919: want = SHAMAN_ELEMENTAL; break;
    case 184920: want = SHAMAN_ENHANCEMENT; break;      case 184922: want = WARLOCK_AFFLICTION; break;
    case 184924: want = WARLOCK_DESTRUCTION; break;     case 184925: want = WARRIOR_ARMS; break;
    case 184926: want = WARRIOR_FURY; break;
    default: break;
  }
  if ( want != SPEC_NONE && e.player->specialization() == want )
    return true;
  e.type = SPECIAL_EFFECT_NONE;
  return false;
}

static void hfc_modifiers( special_effect_t& effect )
{
  if ( !hfc_spec_ok( effect ) )
    return;
  const spell_data_t* drv = effect.driver();
  const item_t* item      = effect.item;
  const std::string nm    = effect.name();
  effect.type = SPECIAL_EFFECT_NONE;  // passive: nothing to proc
  effect.player->register_init_finished_callback( [ drv, item, nm ]( player_t* p ) {
    for ( size_t n = 1; n <= drv->effect_count(); n++ )
    {
      const spelleffect_data_t& fx = drv->effectN( n );
      if ( fx.subtype() != A_ADD_PCT_MODIFIER )
        continue;
      const double x = fx.average( item ) / 100.0;
      if ( x == 0 )
        continue;
      for ( action_t* a : p->action_list )
      {
        if ( !a->data().ok() || !a->data().affected_by( fx ) )
          continue;
        switch ( fx.property_type() )
        {
          case P_GENERIC:     a->base_dd_multiplier *= 1.0 + x; break;
          case P_TICK_DAMAGE: a->base_td_multiplier *= 1.0 + x; break;
          case P_DURATION:    a->dot_duration *= 1.0 + x; break;
          case P_TICK_TIME:   a->base_tick_time *= 1.0 + x; break;
          default: break;
        }
        p->sim->print_debug( "{} {}: {} property {} x{:.4f}", *p, nm, a->name(), (int)fx.property_type(), 1.0 + x );
      }
      if ( fx.property_type() == P_DURATION )
        for ( buff_t* b : p->buff_list )
          if ( b->data().ok() && b->data().affected_by( fx ) && b->buff_duration() > 0_ms )
          {
            b->set_duration( b->buff_duration() * ( 1.0 + x ) );
            p->sim->print_debug( "{} {}: buff {} duration x{:.4f}", *p, nm, b->name(), 1.0 + x );
          }
    }
  } );
}

static void hfc_frozen_obliteration( special_effect_t& effect )
{
  if ( !hfc_spec_ok( effect ) )
    return;
  const double x = hfc::avg( effect, 1 ) / 100.0;
  auto echo = new hfc::echo_t( effect, "frozen_obliteration", spell_data_t::nil(), SCHOOL_FROST );
  auto x_e  = hfc::listener_effect( effect, "hits", PF_MELEE_ABILITY, PF2_ALL_HIT, 1.0 );
  new hfc::cb_t( *x_e,
    []( action_state_t* s ) { return s->result_amount > 0 && s->action->name_str.rfind( "obliterate", 0 ) == 0; },
    [ echo, x ]( action_state_t* s ) { echo->hit( s->target, s->result_amount * x ); } );
  effect.type = SPECIAL_EFFECT_NONE;
}

static void hfc_wandering_plague( special_effect_t& effect )
{
  if ( !hfc_spec_ok( effect ) )
    return;
  const double chance = hfc::avg( effect, 1 ) / 100.0;
  auto echo = new hfc::echo_t( effect, "wandering_plague", effect.player->find_spell( 184899 ), SCHOOL_SHADOWFROST );
  echo->aoe = -1;
  echo->split_aoe_damage = true;
  auto x_e = hfc::listener_effect( effect, "ticks", PF_PERIODIC, PF2_ALL_HIT, chance );  // PF2_PERIODIC_DAMAGE alone registers nothing
  new hfc::cb_t( *x_e,
    []( action_state_t* s ) { return s->result_amount > 0 && hfc::named( s, { "virulent_plague", "frost_fever", "blood_plague", "dread_plague" } ); },
    [ echo ]( action_state_t* s ) { echo->hit( s->target, s->result_amount ); } );
  effect.type = SPECIAL_EFFECT_NONE;
}

static void hfc_pyrosurge( special_effect_t& effect )
{
  if ( !hfc_spec_ok( effect ) )
    return;
  const double chance = hfc::avg( effect, 1 ) / 100.0;
  action_t* fs = create_proc_action<generic_proc_t>( "pyrosurge_flamestrike", effect, effect.player->find_spell( 2120 ) );
  fs->aoe = -1;
  auto x_e = hfc::listener_effect( effect, "fire_blast", PF_MAGIC_SPELL, PF2_ALL_HIT, chance );
  new hfc::cb_t( *x_e, []( action_state_t* s ) { return hfc::named( s, { "fire_blast" } ); },
                 [ fs ]( action_state_t* s ) { fs->execute_on_target( s->target ); } );
  effect.type = SPECIAL_EFFECT_NONE;
}

static void hfc_shatterlance( special_effect_t& effect )
{
  if ( !hfc_spec_ok( effect ) )
    return;
  const double x = hfc::avg( effect, 1 ) / 100.0;
  // Ice Lance computes its damage on impact, after its own cast event: the bonus is decided at the Ice Lance cast
  // (was the previous real cast a Frostbolt?) and read on impact. Frozen Orb / Flurry bolts are not casts.
  struct st_t { bool after_frostbolt = false, boosted = false; };
  auto st = std::make_shared<st_t>();
  auto x_e = hfc::listener_effect( effect, "casts", PF_MAGIC_SPELL | PF_NONE_HARMFUL, PF2_CAST_DAMAGE | PF2_CAST_GENERIC, 1.0 );
  new hfc::cb_t( *x_e, []( action_state_t* s ) { return !s->action->background; },
                 [ st ]( action_state_t* s ) {
                   if ( s->action->name_str == "ice_lance" )
                     st->boosted = st->after_frostbolt;
                   st->after_frostbolt = s->action->name_str == "frostbolt";
                 } );
  effect.player->register_init_finished_callback( [ st, x ]( player_t* p ) {
    for ( action_t* a : p->action_list )
      if ( a->name_str == "ice_lance" )
        a->bs_target_mult.push_back( [ st, x ]( const action_t*, player_t* ) { return st->boosted ? 1.0 + x : 1.0; } );
  } );
  effect.player->register_combat_begin( [ st ]( player_t* ) { st->after_frostbolt = st->boosted = false; } );
  effect.type = SPECIAL_EFFECT_NONE;
}

static void hfc_focus_of_vengeance( special_effect_t& effect )
{
  if ( !hfc_spec_ok( effect ) )
    return;
  player_t* p = effect.player;
  const double per = hfc::avg( effect, 1 ) / 10000.0;  // "${$m1/100}.2%" per stack
  buff_t* b = make_buff( p, "focus_of_vengeance", p->find_spell( 185102 ) );
  auto x_e = hfc::listener_effect( effect, "cs", PF_MELEE_ABILITY, PF2_ALL_HIT, 1.0 );
  new hfc::cb_t( *x_e, []( action_state_t* s ) { return hfc::named( s, { "crusader_strike", "templar_strike", "templar_slash" } ); },
                 [ b ]( action_state_t* ) { b->trigger(); } );
  p->register_init_finished_callback( [ b, per ]( player_t* pl ) {
    for ( action_t* a : pl->action_list )
      a->bs_target_mult.push_back( [ b, per ]( const action_t*, player_t* ) { return 1.0 + per * b->check(); } );
  } );
  effect.type = SPECIAL_EFFECT_NONE;
}

// Furious Sun (Windwalker): X% chance to perform a free Rising Sun Kick after each Fists of Fury, Blackout Kick or normal
// Rising Sun Kick. The free kick is the Rising Sun Kick damage action (no cost, no cooldown, does not chain).
static void hfc_furious_sun( special_effect_t& effect )
{
  if ( !hfc_spec_ok( effect ) )
    return;
  player_t* p = effect.player;
  const double chance = hfc::avg( effect, 1 ) / 100.0;
  // The casts (fists_of_fury, rising_sun_kick) raise no cast event here, so listen to the damage: Blackout Kick's hit,
  // a normal Rising Sun Kick's hit (not the free one), Fists of Fury's FIRST tick of each channel; first target only.
  auto x_e = hfc::listener_effect( effect, "hits", PF_MELEE_ABILITY, PF2_ALL_HIT, 1.0 );
  struct st_t { action_t* rsk = nullptr; action_t* fof = nullptr; bool free_kick = false; };
  auto st = std::make_shared<st_t>();
  new hfc::cb_t( *x_e,
    [ st ]( action_state_t* s ) {
      if ( s->chain_target != 0 || st->free_kick )
        return false;
      if ( hfc::named( s, { "blackout_kick", "rising_sun_kick_damage" } ) )
        return true;
      return s->action->name_str == "fists_of_fury_damage" && st->fof && st->fof->get_dot( s->target )->current_tick == 1;
    },
    [ p, st, chance ]( action_state_t* s ) {
      if ( st->rsk && p->rng().roll( chance ) )
      {
        st->free_kick = true;
        st->rsk->execute_on_target( s->target );
        st->free_kick = false;
      }
    } );
  p->register_init_finished_callback( [ st ]( player_t* pl ) {
    st->rsk = pl->find_action( "rising_sun_kick_damage" );
    st->fof = pl->find_action( "fists_of_fury" );
  } );
  effect.type = SPECIAL_EFFECT_NONE;
}

static void hfc_mental_fatigue( special_effect_t& effect )
{
  if ( !hfc_spec_ok( effect ) )
    return;
  player_t* p = effect.player;
  const double per = hfc::avg( effect, 1 ) / 10000.0;
  const spell_data_t* debuff = p->find_spell( 185104 );
  auto st = std::make_shared<hfc::target_stacks_t>( hfc::target_stacks_t{ p, debuff, "mental_fatigue", {} } );
  auto x_e = hfc::listener_effect( effect, "flay", PF_MAGIC_SPELL | PF_PERIODIC, PF2_ALL_HIT | PF2_PERIODIC_DAMAGE, 1.0 );
  new hfc::cb_t( *x_e, []( action_state_t* s ) { return s->result_amount > 0 && hfc::named( s, { "mind_flay", "mind_flay_insanity" } ); },
                 [ st ]( action_state_t* s ) { st->get( s->target )->trigger(); } );
  p->register_init_finished_callback( [ st, per, debuff ]( player_t* pl ) {
    for ( action_t* a : pl->action_list )
      if ( a->data().ok() && a->data().affected_by( debuff->effectN( 1 ) ) )
        a->bs_target_mult.push_back( [ st, per ]( const action_t*, player_t* t ) { return 1.0 + per * st->stacks( t ); } );
  } );
  effect.type = SPECIAL_EFFECT_NONE;
}

static void hfc_flamelicked( special_effect_t& effect )
{
  if ( !hfc_spec_ok( effect ) )
    return;
  player_t* p = effect.player;
  const spell_data_t* debuff = p->find_spell( 185229 );
  const double per = debuff->effectN( 1 ).average( effect.item ) / 100.0;
  auto st = std::make_shared<hfc::target_stacks_t>( hfc::target_stacks_t{ p, debuff, "flamelicked", {} } );
  auto x_e = hfc::listener_effect( effect, "incinerate", PF_MAGIC_SPELL, PF2_ALL_HIT, 1.0 );
  new hfc::cb_t( *x_e, []( action_state_t* s ) { return hfc::named( s, { "incinerate" } ); },
                 [ st ]( action_state_t* s ) { st->get( s->target )->trigger(); } );
  p->register_init_finished_callback( [ st, per, debuff ]( player_t* pl ) {
    for ( action_t* a : pl->action_list )
      if ( a->data().ok() && a->data().affected_by( debuff->effectN( 1 ) ) )
        a->bs_target_crit.push_back( [ st, per ]( const action_t*, player_t* t ) { return per * st->stacks( t ); } );
  } );
  effect.type = SPECIAL_EFFECT_NONE;
}

static void hfc_toxic_mutilator( special_effect_t& effect )
{
  if ( !hfc_spec_ok( effect ) )
    return;
  const double x = hfc::avg( effect, 1 ) / 100.0;
  effect.player->register_init_finished_callback( [ x ]( player_t* p ) {
    buff_t* env = buff_t::find( p, "envenom" );
    if ( !env )
      return;
    for ( action_t* a : p->action_list )
      if ( a->name_str == "mutilate_mh" || a->name_str == "mutilate_oh" )
        a->bs_target_crit.push_back( [ env, x ]( const action_t*, player_t* ) { return env->check() ? x : 0.0; } );
  } );
  effect.type = SPECIAL_EFFECT_NONE;
}

static void hfc_tactical_surge( special_effect_t& effect )
{
  if ( !hfc_spec_ok( effect ) )
    return;
  const double chance = hfc::avg( effect, 1 ) / 100.0;
  auto x_e = hfc::listener_effect( effect, "swings", PF_MELEE, PF2_ALL_HIT, chance );
  player_t* p = effect.player;
  new hfc::cb_t( *x_e, []( action_state_t* ) { return true; },
                 [ p ]( action_state_t* ) { p->get_cooldown( "colossus_smash" )->reset( false ); } );
  effect.type = SPECIAL_EFFECT_NONE;
}

static void hfc_berserkers_fury( special_effect_t& effect )
{
  if ( !hfc_spec_ok( effect ) )
    return;
  player_t* p = effect.player;
  const double per = hfc::avg( effect, 1 ) / 10000.0;
  buff_t* b = make_buff( p, "berserkers_fury", p->find_spell( 185230 ) )
                  ->set_default_value( per )
                  ->set_pct_buff_type( STAT_PCT_BUFF_HASTE );
  auto x_e = hfc::listener_effect( effect, "swings", PF_MELEE, PF2_ALL_HIT, 1.0 );
  new hfc::cb_t( *x_e, []( action_state_t* ) { return true; }, [ b ]( action_state_t* ) { b->trigger(); } );
  effect.type = SPECIAL_EFFECT_NONE;
}

// ===========================================================================
// SOULDRINKER, the Dragon Soul one-hander, items 78488 / 77193 / 78479.
//
// Deals damage equal to a share of the WEARER'S OWN MAXIMUM HEALTH - not spell
// power, not weapon damage - and heals for twice that. Shares from wowsims/cata,
// sim/common/cata/other_effects.go:
//
//   78488  Looking For Raid   1.3% of max health
//   77193  Normal             1.5%
//   78479  Heroic             1.7%
//
// The three drivers this client carries - 107895, 109832, 109829 - are hollow:
// "Item - Dragon Soul - Proc - Str Tank Sword" (107895) reads 0.000000 for every
// coefficient. That is why the weapon has been a stat stick, and why the share
// is stated here rather than read from the data.
//
// THE SHARE IS READ FROM THE ITEM ID, NOT THE DRIVER. Our three drivers do not
// map cleanly onto wowsims' three (108022 / 109831 / 109828), and getting that
// mapping wrong would silently give the LFR sword the Heroic share. The item id
// is unambiguous and is what the player is actually holding.
//
// Because the damage comes from the wearer's max health, this scales correctly
// at every bracket with no conversion - which is exactly what Gurthalak's flat
// tick damage below does NOT do.
//
// The heal is deliberately not modelled: it changes no damage number, and this
// project does not simulate a healing profile.
void item::souldrinker( special_effect_t& effect )
{
  // 13 Nov 2026, the author: in game every Souldrinker copy stops above level 49. Blizzard's data caps only the Normal
  // driver (107895, max level 49); Raid Finder 109829 and Heroic 109832 (and the Drain Life spells) carry no cap,
  // so those two copies kept firing at 50+. Cap every copy here.
  if ( effect.player->true_level > 49 ) { effect.type = SPECIAL_EFFECT_NONE; return; }

  effect.name_str     = "drain_life";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  // 15% per landed hit, flat - NOT a real PPM and NOT a PPM needing conversion.
  // wowsims model it as a flat chance and chance_on_hit_cb_t rolls per landed
  // hit, so the two agree directly. Converting it would repeat the mistake that
  // put Shadowmourne's rate out on 18 September 2026.
  effect.proc_chance_ = 0.15;
  effect.ppm_         = 0;
  /* the hand rule now lives in chance_on_hit_cb_t, which also lets abilities roll */

  if ( already_built( effect ) )
    return;

  /*
   * MEASURED FROM A COMBAT LOG, 19 September 2026, and it corrects what was here.
   *
   * THERE IS NO DIFFICULTY SPLIT ANY MORE. wowsims' Cataclysm data has 1.3/1.5/
   * 1.7% for LFR/Normal/Heroic, and this code used it. the author's monk was wearing a
   * HEROIC Souldrinker in one hand and an LFR one in the other, and both fired
   * for the same number:
   *
   *     spell 109828 (LFR)     17 hits   296 / 297   crit 593
   *     spell 109831 (Heroic)  12 hits   296 / 297   crit 593
   *
   * If the shares still differed, the LFR weapon would have hit for 226. No
   * value near 226 appears anywhere in the log.
   *
   * 296.5 damage on 14,232 max health is 2.083%. The heal is 616/617, exactly
   * twice the damage, which confirms the other half of the tooltip.
   */
  const double share = 0.02083;

  struct drain_life_t final : public spell_t
  {
    double share;
    // One action per weapon (3 Nov 2026, the author: "nice to know how much my offhand souldrinker did vs main hand").
    // Both swords used to share the name "drain_life", so the report merged them into one line. Each sword always
    // procced on its own; only the name changes, so no damage number moves.
    drain_life_t( const special_effect_t& e, double s )
      : spell_t( e.item && e.item->slot == SLOT_OFF_HAND ? "drain_life_oh" : "drain_life", e.player, e.driver() ), share( s )
    {
      background = may_crit = true;
      // SHADOW school, so it ignores armour - which is most of its value.
      school = SCHOOL_SHADOW;
      // The driver is hollow, so nothing may be inherited from it.
      base_dd_min = base_dd_max = 0.0;
      spell_power_mod.direct = 0.0;
      attack_power_mod.direct = 0.0;
    }

    // Read at execute time, not at construction: resources.max is not populated
    // until the actor is initialised.
    double base_da_min( const action_state_t* ) const override
    { return player->resources.max[ RESOURCE_HEALTH ] * share; }

    double base_da_max( const action_state_t* s ) const override
    { return base_da_min( s ); }
  };

  effect.execute_action = new drain_life_t( effect, share );

  if ( auto cb = dynamic_cast<chance_on_hit_cb_t*>( chance_on_hit( effect ) ) )
    cb->chance_on_hit_item = false;  // an equip aura (trigger 1), not a "Chance on hit" item - see chance_on_hit_cb_t
}

// ===========================================================================
// GURTHALAK, VOICE OF THE DEEPS, items 78487 / 77191 / 78478.
//
// 2% on landed melee to summon a Tentacle of the Old Ones for 12 seconds, and
// SEVERAL can be up at once. pet_spawner_t already handles that - it is what
// Nibelung's Val'kyr uses above - so the hard part needs nothing new.
//
// THE SUMMON IS MODELLED. The damage was zero until the author's 19 Sep 2026 log (275 a tick,
// flat - see TENTACLE_TICK_DAMAGE below). History of why it was zero:
//
// SimulationCraft's own Cataclysm-era implementation (simc-cataclysm,
// engine/sc_unique_gear.cpp, register_gurthalak) is the best source there is for
// this item, and it records the tick damage as FLAT, with no coefficient at all:
//
//     uint32_t tick_damage = heroic ? 12591 : lfr ? 9881 : 11155;
//     tick_power_mod = 0;  base_td = tick_damage;
//     num_ticks = sim -> roll( 0.5 ) ? 9 : 8;   // 3 Mind Flays, 8-9 ticks
//     // "While this spell ID is the one used by all of the tentacles,
//     //  It doesn't have a coeff and each version has static damage"
//
// Those numbers are in PRE-SQUISH units, from a level 85 game. Dropping 11,155
// per tick into a level 35-80 bracket would make Gurthalak trivially best in
// slot at every one of them and quietly corrupt the whole gear ranking. There is
// no sourced conversion factor, and inventing one to fill the gap is precisely
// the failure this project keeps writing down.
//
// The engine cannot rescue it either: spell 52586, the tentacle's own Mind Flay,
// is hollow in this client - _sp_coeff 0, _ap_coeff 0, _scaling_type 0
// (disabled), _base_value 18 - so there is nothing to read.
//
// So the mechanic ships and the damage does not. Gurthalak already ranks as a
// stat stick, so nothing regresses; the sword is understated by exactly its
// proc, and the spawn COUNT is verifiable from a report today. When a log gives
// a real per-tick figure at a known bracket, set TENTACLE_TICK_DAMAGE and
// nothing else in this block has to change.
namespace gurthalak
{
static constexpr timespan_t TENTACLE_TIME = timespan_t::from_seconds( 12 );
static constexpr timespan_t TICK_TIME     = timespan_t::from_seconds( 1 );
// 8 or 9 ticks at even odds in the Cata implementation; the dot is given the
// longer of the two and the pet's 12s life covers it.
static constexpr timespan_t CHANNEL_TIME  = timespan_t::from_seconds( 9 );
// SEE THE NOTE ABOVE. Cata-era flat values were 9881 LFR / 11155 Normal /
// 12591 Heroic, pre-squish, and are NOT safe to use unconverted.
// MEASURED, 19 September 2026, from the author's own combat log across FOUR stat
// states on one level 35 warrior with heroic Gurthalak (78478, item level 49):
//
//     attack power 183 -> 267    246 -> 274    288 -> 275    314 -> 275
//
// FLAT. Attack power moved 72% and the tick moved 3%; at the same max health
// with AP 288 and AP 314 the damage was an identical 275. Spell power never
// varied at all. No stat in the log moves with it.
//
// An earlier staged patch proposed 0.9583 x attack power from a SINGLE data
// point. That fit reproduced the one point exactly and was wrong - at level 80
// it would have inflated the tentacle roughly tenfold and made the sword
// falsely best in slot. A one-point fit is not a measurement.
//
// STILL UNKNOWN: whether 275 is flat across LEVELS. Every measurement is at 35,
// and the author has the sword on one character. Flat errs LOW, which can never
// invent a best in slot.
// THE ENGINE ADDS A FIXED 1.1615, SO THE CONSTANT IS PRE-DIVIDED.
//
// Setting this to the logged 275 produced 319.41 a tick. Overriding the tick,
// persistent, direct and pet-level multipliers all failed to move it: the factor
// is applied to base_td before any of them. Rather than keep digging, it was
// MEASURED - and it is a constant, not a stat:
//
//     level 35 -> 319.4125    level 50 -> 319.4125    level 70 -> 319.4125
//
// Identical at every level unbuffed, so 275/1.1615 is a safe correction rather
// than a fit to one configuration - which is the distinction that made the
// earlier '0.9583 x attack power' proposal wrong.
//
// UNTESTED: raid buffs scale it further (1.2692 with optimal_raid=1). the author's log
// was solo and unbuffed, so whether the real tentacle benefits from raid buffs is
// unknown; the engine's default behaviour is left alone.
static constexpr double TENTACLE_TICK_DAMAGE = 236.7628;  // -> 275 a tick, matching the log

struct lash_of_the_deep_t final : public spell_t
{
  lash_of_the_deep_t( pet_t* p ) : spell_t( "lash_of_the_deep", p )
  {
    school            = SCHOOL_SHADOW;
    base_execute_time = 0_ms;
    trigger_gcd       = 0_ms;
    // THE COOLDOWN IS WHAT STOPS THE SIM HANGING, and it is not optional. With
    // zero cast time, zero GCD and no cooldown, the pet re-executes this at the
    // same timestamp forever and the simulator reports "Simulation stuck" before
    // iteration 0 completes. Nibelung's Val'kyr avoids it the same way, with a
    // cooldown on its Smite; leaving it out here cost one build to find.
    //
    // The duration is the channel itself, so one tentacle channels once and the
    // 12 second life covers it - which is also the Cataclysm implementation's
    // "3 Mind Flays of 3 ticks each", 8-9 ticks in one go.
    //
    // BracketSim 13 Nov 2026: the cooldown WAS CHANNEL_TIME (9 s). The channel starts at the summon and ends 9 s later,
    // the cooldown came back at that same moment, inside the 12 s life, so every tentacle channelled TWICE - and the second
    // channel kept ticking after the tentacle was gone: 18 ticks per tentacle, double the 8-9 the Cataclysm implementation
    // gives. A cooldown longer than the life means one channel per tentacle.
    cooldown->duration = TENTACLE_TIME * 2;
    // Cannot miss, can crit on its ticks, and is NOT hasted - all three from the
    // Cataclysm implementation.
    may_miss          = false;
    may_crit          = false;
    tick_may_crit     = true;
    hasted_ticks      = false;
    base_td           = TENTACLE_TICK_DAMAGE;
    base_tick_time    = TICK_TIME;
    dot_duration      = CHANNEL_TIME;
    // Flat damage: the tentacle inherits no scaling, matching the source.
    spell_power_mod.tick  = 0.0;
    attack_power_mod.tick = 0.0;
  }

  /*
   * FLAT MEANS FLAT, including the owner's damage multipliers.
   *
   * Zeroing the power coefficients was not enough. With base_td at the measured
   * 275, the engine still produced 319.41 a tick UNBUFFED on the author's exact
   * configuration - a level 35 warrior with the heroic sword at item level 49 -
   * because the pet inherits the owner's composite damage multipliers.
   *
   * His combat log says otherwise: base 275, actual 276. A multiplier of 1.0036,
   * not 1.16. The tentacle is a fixed add with a fixed channel and it does not
   * scale with the character, which is exactly what SimulationCraft's own
   * Cataclysm implementation modelled (tick_power_mod = 0, base_td = flat).
   *
   * Returning 1.0 here makes the engine agree with the log instead of being 16%
   * over it, and 16% of a proc that fires on 2% of hits is the difference
   * between a stat stick and a falsely attractive weapon.
   */
  /*
   * A DOT SNAPSHOTS ITS MULTIPLIER WHEN IT IS APPLIED, so overriding the tick
   * multiplier alone changed nothing - the damage was still 319.41 against a
   * logged 275. Both are pinned here.
   */
  double composite_ta_multiplier( const action_state_t* ) const override
  { return 1.0; }

  double composite_persistent_multiplier( const action_state_t* ) const override
  { return 1.0; }

  double composite_da_multiplier( const action_state_t* ) const override
  { return 1.0; }
};

struct tentacle_pet_t final : public pet_t
{
  tentacle_pet_t( player_t* owner )
    : pet_t( owner->sim, owner, "tentacle_of_the_old_ones", true, true )
  {
    // 58078, not 57734 - the combat log names the real creature.
    npc_id = 58078;
  }

  action_t* create_action( util::string_view name, util::string_view options ) override
  {
    if ( name == "lash_of_the_deep" )
      return new lash_of_the_deep_t( this );
    return pet_t::create_action( name, options );
  }

  void init_action_list() override
  {
    pet_t::init_action_list();
    if ( action_list_str.empty() )
      get_action_priority_list( "default" )->add_action( "lash_of_the_deep" );
  }

  resource_e primary_resource() const override
  { return RESOURCE_MANA; }

  /*
   * The tentacle is a FIXED ADD with a FIXED channel. the author's combat log is
   * unambiguous: base 275, actual 276, a multiplier of 1.0036 - while the engine
   * was applying 1.1615 through the pet's inherited damage multipliers.
   */
  double composite_player_multiplier( school_e ) const override
  { return 1.0; }
};

struct gurthalak_cb_t final : public chance_on_hit_cb_t
{
  spawner::pet_spawner_t<tentacle_pet_t> spawner;
  // THE SPAWN COUNTER EXISTS BECAUSE THE DAMAGE IS ZERO. A pet that deals no
  // damage is omitted from the report entirely, so without this the only proof
  // the proc works at all is a debug log - which is no use to anyone checking it
  // later. The counter makes the rate readable in an ordinary report, and the
  // rate is the half of this item that IS sourced.
  proc_t* spawn_proc;

  gurthalak_cb_t( const special_effect_t& effect )
    : chance_on_hit_cb_t( effect ),
      spawner( "tentacle_of_the_old_ones", effect.player,
               []( player_t* owner ) { return new tentacle_pet_t( owner ); } ),
      spawn_proc( effect.player->get_proc( "Gurthalak: Tentacle of the Old Ones" ) )
  {
    spawner.set_default_duration( TENTACLE_TIME );
  }

  void execute( const spell_data_t*, player_t*, action_state_t* ) override
  {
    spawner.spawn();
    spawn_proc->occur();
  }
};
}  // namespace gurthalak

void item::gurthalak( special_effect_t& effect )
{
  using namespace gurthalak;

  effect.name_str     = "gurthalak";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  // 2% per landed hit, from wowsims/cata sim/common/cata/gurthalak.go. The
  // Cataclysm SimC read it from the driver's own proc_chance(); ours is hollow,
  // so it is stated.
  effect.proc_chance_ = 0.02;
  effect.ppm_         = 0;
  /* the hand rule now lives in chance_on_hit_cb_t, which also lets abilities roll */
  //
  // NOT MODELLED: Bloodthirst (23881) and Heroic Leap (6544) proc Gurthalak from
  // EITHER hand, while every other ability only procs it from the hand the sword
  // is in. chance_on_hit_cb_t enforces the hand rule uniformly. The exception is
  // two lines, matters only to a Fury warrior, and has not been measured at
  // these brackets - so it is left out on purpose rather than by oversight.
  effect.disable_action();

  new gurthalak_cb_t( effect );
}

// Thunderfury, Blessed Blade of the Windseeker, item 19019.
//
//   21992  driver, ItemEffect type 2 (chance on hit). Everything it needs
//          survives in this build's data:
//            effect 1  Nature resistance debuff, chain targets 5
//            effect 2  School Damage, nature, the coefficient the hit scales on
//            effect 3  Trigger Spell 27648, the attack-speed cyclone
//
// Asked for by the author on 10 September 2026 alongside Eskhandar's Right Claw. It
// was never registered, so the sword equipped, its tooltip read correctly, and
// the proc did nothing at all.
//
// Only the DAMAGE is modelled. The Nature resistance debuff has nothing to bite
// on in a damage sim - the target has no resistance to strip - and the cyclone
// slows the TARGET's attack speed, which is a tanking mechanic this sim does not
// price. Both are deliberately left out rather than guessed at.
void item::thunderfury( special_effect_t& effect )
{
  effect.name_str     = "thunderfury";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  // SIX PPM, NOT ONE - and this one was actually wrong, not merely uncited.
  //
  // Every chance-on-hit weapon in this file was given the same 1.0 basis because
  // nothing in the client data carries a rate. wowsims researched them per item,
  // and Thunderfury is the one where that assumption missed badly:
  //
  //   wowsims/classic sim/common/item_effects.go:2406-2410
  //     core.NewItemEffect(Thunderfury, func(agent core.Agent) {
  //       procMask := character.GetProcMaskForItem(Thunderfury)
  //       ppmm := character.AutoAttacks.NewPPMManager(6.0, procMask)
  //
  // At 2.6 seconds that is 26% per hit rather than 4.3% - the sword procs six
  // times as often as this port has been simulating it since 10 September 2026,
  // which matches its reputation in game far better than 1.0 did.
  //
  // 15 Oct 2026, checked against raid logs (boss fights, white swings with no other hit within 40 ms): Protection
  // paladins (sword and shield) 529 procs from 1955 = 27.1% a swing, as this gives - the item is a 2.6 sec one-hander in
  // this client. Brewmasters wielding TWO read 14.0%: only the main-hand copy procs, as already_built() makes it here.
  effect.proc_chance_ = chance_on_hit_from_ppm( 6.0, 2.6 );
  effect.ppm_         = 0;
  /* the hand rule now lives in chance_on_hit_cb_t, which also lets abilities roll */

  if ( already_built( effect ) )
    return;

  struct thunderfury_t final : public spell_t
  {
    thunderfury_t( const special_effect_t& e )
      : spell_t( "thunderfury", e.player, e.driver() )
    {
      background = may_crit = true;
      // The lightning jumps, and effect 1 is where the game records how far.
      aoe = as<int>( e.driver()->effectN( 1 ).chain_target() );
      // Effect 2 is the damage; effect 1 is the resistance debuff, so the
      // amount has to be taken from the right one.
      base_dd_min = base_dd_max = e.driver()->effectN( 2 ).average( e.item );
      // The item's own level drives it - the spell is flagged "Scales with
      // Casting Item's Level" - and average( item ) is what reads that.
    }
  };

  effect.execute_action = new thunderfury_t( effect );

  chance_on_hit( effect );
}

// BracketSim: Sulfuras, Hand of Ragnaros, item 17182 - which was simply never
// registered, so the hammer equipped, read correctly, and did nothing.
//
// This is a REGISTRATION, not a reconstruction. The client still carries both of
// its effects in full:
//
//   17182 -> spell 21162  Fireball    type 2 (chance on hit)
//   17182 -> spell 21142  Immolation  type 1 (passive)
//
// Only the Fireball is wired up. Immolation is a damage SHIELD - "deals 13.9
// Fire damage to anyone who strikes you with a melee attack" - which needs the
// boss to be swinging at you. A patchwerk actor is not a tank taking hits, so
// modelling it would credit damage that only someone actually tanking would see.
//
// RATE: wowsims/classic sim/common/item_effects.go, "Hand of Ragnaros Trigger",
// `PPM: 1, // Estimated based on data from WoW Armaments Discord`. Their own
// comment calls it an estimate, so it travels as one - but an estimate from
// people who measured the hammer beats this project having no figure at all.
//
// `ppm_` rather than a precomputed chance, so the rate follows the hammer's real
// speed instead of one baked in here. Sulfuras is a 3.7 second two-hander, which
// at 1 PPM is about 6% per landed hit.
void item::sulfuras( special_effect_t& effect )
{
  effect.name_str     = "fireball_hand_of_ragnaros";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  effect.ppm_         = 1.0;
  effect.proc_chance_ = 0;
  /* the hand rule now lives in chance_on_hit_cb_t, which also lets abilities roll */

  if ( effect.player->find_action( effect.name_str ) )
    return;

  // 21162 is both halves at once - 757-926 fire on impact plus 41.7 every two
  // seconds for ten - and both scale with the hammer's item level.
  effect.execute_action = create_proc_action<generic_proc_t>( effect.name_str, effect, effect.driver() );
  chance_on_hit( effect );
}

// BracketSim (26 Sep 2026): Masquerade Gown, item 28578 - "Love Struck".
//
// A RECONSTRUCTION: the client no longer carries spell 34584 (the driver) or 34585 (the buff), so
// nothing here can be read from data. Values from the item's Wowhead tooltip, confirmed by the author
// 26 Sep 2026 from the spell page: Versatility +145 for 15 sec, 10% chance on spell cast, 50 sec
// cooldown. (The buff's own page shows 355 "at level 90"; the item tooltip's 145 is the figure used.)
// "On spell cast" = a spell, harmful or helpful - never a melee or ranged attack.
void item::love_struck( special_effect_t& effect )
{
  effect.name_str     = "love_struck";
  effect.type         = SPECIAL_EFFECT_EQUIP;
  effect.proc_flags_  = PF_MAGIC_SPELL | PF_NONE_HARMFUL | PF_MAGIC_HEAL;
  effect.proc_flags2_ = PF2_ALL_CAST;
  effect.proc_chance_ = 0.10;
  effect.ppm_         = 0;
  effect.cooldown_    = timespan_t::from_seconds( 50 );

  auto buff = buff_t::find( effect.player, "love_struck" );
  if ( !buff )
  {
    auto sb = make_buff<stat_buff_t>( effect.player, "love_struck", spell_data_t::nil() );
    sb->add_stat( STAT_VERSATILITY_RATING, 145 );
    sb->set_duration( timespan_t::from_seconds( 15 ) );
    sb->set_max_stack( 1 );
    buff = sb;
  }
  effect.custom_buff = buff;

  new dbc_proc_callback_t( effect.player, effect );
}

void item::bonereavers_edge( special_effect_t& effect )
{
  effect.name_str     = "bonereavers_edge";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  // Chance on hit, not real PPM - see the note above chance_on_hit_from_ppm.
  // the author, 10 September 2026: "chance on hit works the same for all weps...
  // Once you get one logic it ports to all chance on hit." It does: this is the
  // same ItemEffect type 2 as the Jackhammer, and there is nothing
  // item-specific about the model, only the weapon's speed.
  //
  /*
   * TWO PPM, AND IT WAS BRIEFLY THREE. The retraction is the useful part.
   *
   * RATE: wowsims/classic sim/common/item_effects.go:735,
   * `CreateWeaponProcSpell(BonereaversEdge, "Bonereaver's Edge", 2.0, ...)`.
   *
   * On 18 September this was raised to 3.0 on a measurement from the author's own
   * retail logs: Kleaveland, a Fury warrior carrying Bonereaver's Edge in the
   * MAIN hand, read 3,948 procs over 23,835 main-hand hits = 2.76 PPM across 13
   * fights. The Jackhammer in his off hand was the control and reproduced its
   * own 1.0.
   *
   * Two single-target ICC fights on a DIFFERENT character then contradicted it.
   * Heavymetl, Bonereaver's Edge in the OFF hand:
   *
   *     Queen Lana'thel   31 procs /  273 OH hits = 11.4%  -> 1.89 PPM
   *     Sindragosa        27 procs /  203 OH hits = 13.3%  -> 2.22 PPM
   *     together          58 procs /  476 OH hits = 12.2%  -> 2.03 PPM
   *
   * That is 2.0 on the nose, from a second character, on single target, and it
   * agrees with wowsims exactly.
   *
   * THE FAULT IS THE METHOD, NOT EITHER WEAPON. Warcraft Logs does not say
   * which hand a hit came from, so both numbers rest on splitting damage events
   * by ability id, and the bias runs in OPPOSITE directions for the two hands:
   * over-counting off-hand hits reads a main-hand weapon high and an off-hand
   * weapon low. Bonereaver's read high in the main hand and low in the off
   * hand; the Jackhammer read 6% low in the off hand. That is the signature of
   * an attribution error, and it means a rate must not be changed on this
   * method alone.
   *
   * So the cited number stands and the measurement is kept as evidence rather
   * than as an answer: test-results/chance-on-hit-rates.json.
   */
    /*
   * THE RATE IS MEASURED, and it came DOWN.
   *
   * Two warriors in the author's own logs, pooled
   * (audits/2026-09-18-chance-on-hit-rate-from-combatlog.py):
   *
   *     985 procs, 3,407 white swings, 15,030 physical ability hits
   *     985 / 18,437 = 0.0534 per landed melee hit
   *
   * The two read 0.0519 and 0.0515 independently, which is the agreement that
   * makes this trustworthy: different characters, different ability mixes, same
   * per-hit rate. Both are warriors, so almost all of their damage is physical
   * and the denominator needs no judgement call - unlike Shadowmourne's.
   *
   * 0.0534 per hit on a 3.6 second two-hander is 0.89 PPM.
   *
   * WHY THIS IS LOWER THAN THE 2.76-3.0 THIS PROJECT READ ON 17 SEPTEMBER, and
   * it is not a contradiction. That figure divided procs by AUTO ATTACKS only,
   * inferred per hand from Warcraft Logs, which does not record which hand a
   * swing came from. This divides by every landed melee hit, which is what the
   * engine now rolls on. Same procs, different denominator, and only one of the
   * two denominators matches the model.
   *
   * IT DID NOT, and the rate is back to wowsims' 2.0 (8 October 2026). The
   * 0.0534 divided by the hits of BOTH hands, while the engine rolls a weapon's
   * chance on hit only on its OWN hand's hits (chance_on_hit_cb_t) - so a dual
   * wielder got half the procs, and a two-hander got the both-hands rate on one
   * hand. Per hit of the weapon's own hand:
   *
   *     the two warriors above, 0.0519 / 0.0515 per hit of either hand  -> ~0.105
   *     a test character, Fury, Bonereaver's in the OFF hand, 16 / 170 OH hits = 0.094
   *     a test character, Blood, two-hander, 4 / 40 hits                     = 0.100
   *     wowsims 2.0 PPM at its 3.4 second speed                          = 0.113
   *
   * The Fury log held three stacks most of the fight; at 0.0534 the engine
   * averaged 1.2 stacks on the same character.
   */
  {
    const weapon_t* w = effect.item ? effect.item->weapon() : nullptr;
    effect.proc_chance_ = chance_on_hit_from_ppm(
        2.0, ( w && w->swing_time > timespan_t::zero() ) ? w->swing_time.total_seconds() : 3.4 );
  }
  effect.ppm_         = 0;
  /* the hand rule now lives in chance_on_hit_cb_t, which also lets abilities roll */

  if ( already_built( effect ) )
    return;

  auto buff = make_buff<stat_buff_t>( effect.player, effect.name_str, effect.driver(), effect.item );
  buff->set_chance( 1.0 );
  effect.custom_buff = buff;

  chance_on_hit( effect );
}

/*
 * BracketSim: armor-shred weapons, 8 October 2026 - Phantom Blade (7961),
 * Vibroblade (9485), Annihilator (12798). Each is a chance-on-hit DEBUFF that
 * lowers the target's armor; until now all three were simulated as stat sticks.
 *
 *     9806    Phantom Strike   20 sec
 *     144260  Puncture Armor   30 sec
 *     16928   Armor Shatter    45 sec, stacks to 3
 *
 * AMOUNTS are the client's own, effect 1 scaled by the weapon's item level.
 * the author's level 30 Fury log (WoWCombatLog-100726_234457) records the dummy's
 * armor on every hit: 340 -> 304 -> 267 for Armor Shatter's first two stacks,
 * -23 for Phantom Strike, 207 with both up - both weapons at item level 13.
 *
 * STACKING (BossStats, the author's addon): Phantom Strike adds to either of the other
 * two; Puncture Armor and Armor Shatter do not stack - the larger counts. The
 * same debuff from a teammate (bracketsim_ally_armor_shred) does not add to the
 * wearer's own either; the larger counts.
 *
 * "Max Aura Level 49" in the spell data is not about the TARGET (the log shows
 * all of it on a level 70 dummy) but the WEARER: this engine does not find the
 * three spells for a character above 49, so they work in the 30-45 brackets
 * only (BossStats says the same). Item levels there: Phantom Blade and
 * Annihilator 13, Vibroblade 33, at every level 30-45.
 *
 * RATES, per landed hit of the weapon's own hand (the hand rule in
 * chance_on_hit_cb_t, as for Bonereaver's Edge), from the same log: 51 seconds,
 * 170 main-hand and 142 off-hand hits. Phantom Strike 18 procs, Armor Shatter
 * 11. The log does not say which hand held which, so the mean of the two hands
 * is used: 0.115 and 0.071 per hit, 2.7 and 1.6 PPM at their 2.6 speed. Small
 * samples (18 and 11 procs). Vibroblade 1.4 PPM from an Outlaw log (9 procs) - see item::vibroblade.
 */
namespace armor_shred
{
// One per target: what the three debuffs (own and a teammate's) currently take
// off its armor, applied as a stat change so every hit reads it.
struct ledger_t final : public buff_t
{
  double applied = 0;

  ledger_t( player_t* t ) : buff_t( t, "bracketsim_armor_shred" )
  {
    set_quiet( true );
  }

  // Created before any of the debuffs, so it resets first: the stats were just
  // reset to initial, and the debuffs' own expiry below must not add back armor
  // that is no longer missing.
  void reset() override
  {
    applied = 0;
    buff_t::reset();
  }

  double value_of( util::string_view name ) const
  {
    buff_t* b = buff_t::find( player, name );
    return b && b->check() ? b->check_stack_value() : 0.0;
  }

  void update()
  {
    double phantom = std::max( value_of( "phantom_strike" ), value_of( "ally_phantom_strike" ) );
    double big     = std::max( { value_of( "puncture_armor" ), value_of( "ally_puncture_armor" ),
                                 value_of( "armor_shatter" ), value_of( "ally_armor_shatter" ) } );
    // Dazzling Longsword's Faerie Fire stacks with none of the others: it counts only when it is worth more than they are
    // together (see item::dazzling_longsword).
    double total   = std::max( phantom + big, value_of( "dazzling_faerie_fire" ) );
    double want    = std::clamp( total, 0.0, std::max( 0.0, player->current.stats.armor + applied ) );
    double delta   = want - applied;
    if ( delta > 0 )
      player->stat_loss( STAT_ARMOR, delta );
    else if ( delta < 0 )
      player->stat_gain( STAT_ARMOR, -delta );
    applied = want;
    sim->print_debug( "{} armor shred now {} (armor {})", *player, want, player->current.stats.armor );
  }
};

static ledger_t* ledger( player_t* t )
{
  if ( buff_t* b = buff_t::find( t, "bracketsim_armor_shred" ) )
    return debug_cast<ledger_t*>( b );
  return make_buff<ledger_t>( t );
}

/*
 * FLAT AMOUNTS, read off the target's armor in the author's logs (11 Oct 2026, the author: "these are flat values and dont scale"):
 * Phantom Strike 23 (340 -> 317 on its own, WoWCombatLog-101126_200657; 23 again in 100726_234457 - its tooltip says
 * 46, the game takes 23), Puncture Armor 90 (268 -> 178, same log), Armor Shatter 110 at 3 stacks (340 -> 304 -> 267
 * -> 230: 36/37/37). The spell data's item-level scaling gave the same at the item levels these drop at, but a
 * teammate's or an upgraded copy must not change them.
 */
static double flat_amount( util::string_view name )
{
  if ( name == "phantom_strike" || name == "ally_phantom_strike" )
    return 23.0;
  if ( name == "puncture_armor" || name == "ally_puncture_armor" )
    return 90.0;
  if ( name == "armor_shatter" || name == "ally_armor_shatter" )
    return 110.0 / 3.0;  // per stack
  if ( name == "dazzling_faerie_fire" )
    return 67.0;  // the tooltip's figure, not yet read off a log (see item::dazzling_longsword)
  return 0.0;
}

// Get or create a debuff on the target. `amount` is armor removed per stack.
static buff_t* debuff( player_t* t, util::string_view name, const spell_data_t* s, double amount )
{
  ledger_t* l = ledger( t );
  if ( buff_t* b = buff_t::find( t, name ) )
    return b;
  return make_buff( t, name, s )
    ->set_chance( 1.0 )
    ->set_default_value( amount )
    ->set_stack_change_callback( [ l ]( buff_t*, int, int ) { l->update(); } );
}

struct shred_cb_t final : public chance_on_hit_cb_t
{
  std::string name;
  const spell_data_t* spell;
  double amount;

  shred_cb_t( const special_effect_t& effect, util::string_view n, double a )
    : chance_on_hit_cb_t( effect ), name( n ), spell( effect.driver() ), amount( a )
  {
  }

  void execute( const spell_data_t*, player_t* target, action_state_t* state ) override
  {
    player_t* t = state && state->target ? state->target : target;
    if ( !t || !t->is_enemy() )
      return;
    debuff( t, name, spell, amount )->trigger();
  }
};

static void weapon( special_effect_t& effect, util::string_view name, double ppm )
{
  // One callback per item: whatever runs an initializer twice must not double the rate (see already_built).
  std::string marker = fmt::format( "{}_{}", name, effect.item ? effect.item->slot_name() : "none" );
  if ( buff_t::find( effect.player, marker ) )
    return;
  make_buff( effect.player, marker )->set_quiet( true );

  effect.name_str     = name;
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  const weapon_t* w   = effect.item ? effect.item->weapon() : nullptr;
  effect.proc_chance_ = chance_on_hit_from_ppm(
      ppm, ( w && w->swing_time > timespan_t::zero() ) ? w->swing_time.total_seconds() : 2.6 );
  effect.ppm_         = 0;
  effect.weapon_proc  = false;
  effect.proc_flags_ |= PF_MAGIC_SPELL;  // see lands_as_melee_hit

  double amount = flat_amount( name );
  effect.player->sim->print_debug( "{} {} removes {} armor per stack, {:.4f} per hit", *effect.player, name, amount,
                                   effect.proc_chance_ );

  // Built now rather than on the first proc, so every target's report lists them.
  for ( player_t* t : effect.player->sim->target_list )
    debuff( t, name, effect.driver(), amount );

  new shred_cb_t( effect, name, amount );
}

struct ally_t
{
  const char* option;
  const char* name;
  unsigned spell_id;
};

static constexpr ally_t ALLY[] = {
  { "phantom_blade", "ally_phantom_strike", 9806 },
  { "vibroblade", "ally_puncture_armor", 144260 },
  { "annihilator", "ally_armor_shatter", 16928 },
};
}  // namespace armor_shred

void item::phantom_blade( special_effect_t& effect )
{
  armor_shred::weapon( effect, "phantom_strike", 2.7 );
}

void item::vibroblade( special_effect_t& effect )
{
  // 1.4 PPM: the author's level 30 Outlaw log (Vibroblade main hand), 9 procs in 60 seconds against ~150 hits the engine
  // rolls a main-hand weapon on. Nine procs: a rough number, but the 1.0 it replaces was a guess.
  armor_shred::weapon( effect, "puncture_armor", 1.4 );
}

void item::annihilator( special_effect_t& effect )
{
  armor_shred::weapon( effect, "armor_shatter", 1.6 );
}

/*
 * DAZZLING LONGSWORD (869, 1 Nov 2026, the author: "code this in just so people who have it can sim it"; on no loot table).
 * Chance on hit: Faerie Fire (13752), the target's armor -67 for 30 sec. Like the three above its spell stops at
 * level 49, so it works in the 30-45 brackets only. Rate 0.17 PPM: a ranked log of a level 30 Outlaw Rogue with it
 * in the off hand, 11 procs in 1,486 hits (0.74% a hit at 2.6 speed). The 67 is the tooltip's (Phantom Strike's
 * tooltip doubled what the game takes). STACKING (1 Nov 2026, the author): it does not stack with Vibroblade or Phantom
 * Blade; Annihilator is treated the same. With others up it counts only when it is worth more than they are together.
 */
void item::dazzling_longsword( special_effect_t& effect )
{
  armor_shred::weapon( effect, "dazzling_faerie_fire", 0.17 );
}

/*
 * bracketsim_ally_armor_shred=<weapon>:<item level>/... - a teammate keeps that
 * weapon's debuff on the boss for the whole fight (full stacks, 100% uptime).
 * Weapons: phantom_blade, vibroblade, annihilator. The item level is the
 * teammate's copy, which sets the amount exactly as the wearer's own does.
 */
static void ally_armor_shred( player_t* p, util::string_view option )
{
  if ( option.empty() || p->is_enemy() )
    return;

  for ( auto entry : util::string_split<util::string_view>( option, "/" ) )
  {
    auto parts = util::string_split<util::string_view>( entry, ":" );
    if ( parts.size() != 2 )
      throw std::invalid_argument( "bracketsim_ally_armor_shred wants <weapon>:<item level>/..." );
    unsigned ilvl = util::to_unsigned( parts[ 1 ] );
    if ( ilvl == 0 )
      throw std::invalid_argument( fmt::format( "bracketsim_ally_armor_shred: bad item level '{}'", parts[ 1 ] ) );

    const armor_shred::ally_t* found = nullptr;
    for ( const auto& a : armor_shred::ALLY )
      if ( parts[ 0 ] == a.option )
        found = &a;
    if ( !found )
      throw std::invalid_argument( fmt::format(
          "bracketsim_ally_armor_shred: unknown weapon '{}' (phantom_blade, vibroblade, annihilator)", parts[ 0 ] ) );

    const spell_data_t* s = p->find_spell( found->spell_id );
    if ( !s->ok() )
      throw std::invalid_argument( fmt::format( "bracketsim_ally_armor_shred: spell {} missing", found->spell_id ) );
    double amount   = armor_shred::flat_amount( found->name );  // flat (11 Oct 2026); the item level is accepted, not used
    int stacks      = std::max( 1, as<int>( s->max_stacks() ) );
    p->sim->print_debug( "{} teammate {} at item level {}: {} armor x{}", *p, found->option, ilvl, amount, stacks );

    for ( player_t* t : p->sim->target_list )
    {
      buff_t* b = armor_shred::debuff( t, found->name, s, amount );
      b->set_duration( timespan_t::zero() );
      p->register_combat_begin( [ b, stacks ]( player_t* ) { b->trigger( stacks ); } );
    }
  }
}

struct manifest_anger_t final : public attack_t
{
  attack_t* source_auto_attack;

  manifest_anger_t( player_t* p )
    : attack_t( "manifest_anger", p, p->find_spell( 71433 ) ), source_auto_attack( nullptr )
  {
    background = true;
    callbacks = true;
    may_crit = true;

    // 50% WEAPON DAMAGE, WITHOUT THE LOW-LEVEL AUTO-ATTACK TUNING (8 Oct 2026). It used to take half of a complete auto
    // attack, low-level auto-attack multiplier included (x5.87 for a level 30 Outlaw): 377 before armor a hit. the author's
    // level 30 Outlaw log (WoWCombatLog-100826_164121, 33 hits): base 65-67 off the main hand (71433) and 31-33 off the
    // off hand (71434) - 0.5 x this engine's weapon damage (128.55 / 63.2 with the off-hand penalty). In game the jar
    // was 1.5% of the damage; the engine said 7.7%.
    weapon_multiplier = 0.5;
  }

  // Its spell (71433) is missing from this client, so its hits fell under no proc type and reached no proc at all.
  // In game they proc like any melee hit - the author's Fury log has motes and Soul Fragments landing with them (8 Oct 2026).
  proc_types proc_type() const override
  {
    return PROC1_MELEE_ABILITY;
  }

  double composite_target_multiplier( player_t* target ) const override
  {
    return source_auto_attack ? source_auto_attack->composite_target_multiplier( target )
                              : attack_t::composite_target_multiplier( target );
  }

  double composite_crit_chance() const override
  {
    return source_auto_attack ? source_auto_attack->composite_crit_chance()
                              : attack_t::composite_crit_chance();
  }
};

struct tiny_abomination_cb_t final : public dbc_proc_callback_t
{
  buff_t* motes;
  manifest_anger_t* manifest_anger;
  attack_t* first_mote_attack;
  weapon_t* first_mote_weapon;

  tiny_abomination_cb_t( const special_effect_t& effect, buff_t* b )
    : dbc_proc_callback_t( effect.item, effect ),
      motes( b ),
      manifest_anger( new manifest_anger_t( effect.player ) ),
      first_mote_attack( nullptr ),
      first_mote_weapon( nullptr )
  {
  }

  void reset() override
  {
    dbc_proc_callback_t::reset();
    first_mote_attack = nullptr;
    first_mote_weapon = nullptr;
  }

  void trigger( const proc_data_t& source_data, player_t* target, action_state_t* state,
                proc_trigger_type_e type ) override
  {
    // Manifest Anger itself gives motes (8 October 2026): the driver carries "Can Proc From Procs", and the author's Fury log
    // shows motes landing with Manifest Anger hits. The motes are spent before it strikes, so it cannot chain.
    if ( !counts( state ) )
    {
      return;
    }

    dbc_proc_callback_t::trigger( source_data, target, state, type );
  }

  /*
   * WEAPONLESS MELEE ABILITIES COUNT (8 October 2026). A Brewmaster's Rushing Jade Wind, Spinning Crane Kick and Keg
   * Smash carry no weapon in this engine, so the jar gave that monk 40 motes a minute; poisons have none either. the author's
   * logs, jar worn: 633 isolated Rushing Jade Wind hits gave 639 motes, Crane Kick 31/31, Keg Smash 16/17 (Brewmaster);
   * Assassination 121 motes from 119 melee hits counting the 43 Deadly Poison hits. lands_as_melee_hit decides.
   */
  static bool counts( const action_state_t* s )
  {
    return lands_as_melee_hit( s, false ) || frost_two_hand_cast( s );
  }

  /*
   * FROST STRIKE AND OBLITERATE WITH A TWO-HAND WEAPON GIVE ONE MOTE MORE THAN THEIR STRIKES (11 Oct 2026, the author's level
   * 30 Frost DK dummy log, 2H + jar): Frost Strike 2 motes a cast (one damage strike, 325464), Obliterate 3 (two
   * strikes, 325461 + 1264084), every cast. Both casts also trigger the dual-wield strikes (222026 / 222024), which
   * deal nothing with a 2H - the likely extra. Rogue casts built the same way (Mutilate) give none, so it is these two
   * only, and only with a 2H; the jar only (Shadowmourne in the same log rolled about twice per Obliterate, not three).
   */
  static bool frost_two_hand_cast( const action_state_t* s )
  {
    if ( !s || !s->action || s->result_amount > 0 )
      return false;
    const unsigned id = s->action->data().id();
    if ( id != 49143 && id != 49020 )
      return false;
    const player_t* p = s->action->player;
    return p && p->main_hand_weapon.group() == WEAPON_2H;
  }

  void execute( const spell_data_t*, player_t* target, action_state_t* state ) override
  {
    if ( !counts( state ) || !motes->trigger() )
      return;

    if ( motes->check() == 1 )
    {
      first_mote_weapon = state->action->weapon ? state->action->weapon : &listener->main_hand_weapon;
      first_mote_attack = first_mote_weapon->slot == SLOT_OFF_HAND ? listener->off_hand_attack
                                                                   : listener->main_hand_attack;
    }

    if ( motes->check() < motes->max_stack() )
      return;

    manifest_anger->source_auto_attack = first_mote_attack;
    manifest_anger->weapon = first_mote_weapon ? first_mote_weapon
                           : state->action->weapon ? state->action->weapon : &listener->main_hand_weapon;
    first_mote_attack = nullptr;
    first_mote_weapon = nullptr;
    motes->expire();
    manifest_anger->execute_on_target( target );
  }
};

void item::tiny_abomination_in_a_jar( special_effect_t& effect )
{
  effect.name_str     = "tiny_abomination_in_a_jar";
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  /*
   * EVERY HIT, not half of them (8 October 2026). Both drivers, 71406 and 71545,
   * read "Proc Chance: 100%" in this client. the author's level 30 Fury log (heroic jar,
   * 7 motes): about 1.07 motes per landed melee hit over 679 hits, 103 Manifest
   * Anger strikes in two minutes. At 0.5 the engine gave the same character 24 in
   * 85 seconds against the log's 56 in 66.
   */
  effect.proc_chance_ = 1.0;
  /*
   * Minuscule Abomination in a Jar (183650, Timewalking, 5 Nov 2026), driver 348249: the same jar, 8 motes (71432) and
   * Manifest Anger, but its own driver reads 50% and a 1 sec internal cooldown. No log of it, so its own data rules: the
   * 50% here, the cooldown from the driver (special_effect_t::cooldown).
   */
  if ( effect.spell_id == 348249 )
    effect.proc_chance_ = effect.driver()->proc_chance();
  effect.proc_flags_ |= PF_MAGIC_SPELL;  // see lands_as_melee_hit

  const unsigned mote_count = effect.spell_id == 71545 ? 7U : 8U;
  auto motes = make_buff( effect.player, "mote_of_anger", effect.player->find_spell( 71432 ) );
  motes->set_max_stack( mote_count );
  motes->set_chance( 1.0 );
  effect.custom_buff = motes;

  auto* cb = new tiny_abomination_cb_t( effect, motes );
  listen_for_bleed_landings( effect, cb );

  // The two-hand Frost Strike / Obliterate cast deals no damage, so like the bleeds it only "lands" (see
  // tiny_abomination_cb_t::frost_two_hand_cast): its own landing listener, which hands nothing else on.
  struct frost_cast_landing_cb_t final : public dbc_proc_callback_t
  {
    dbc_proc_callback_t* main;
    frost_cast_landing_cb_t( const special_effect_t& e, dbc_proc_callback_t* m ) : dbc_proc_callback_t( e.player, e ), main( m ) {}
    void trigger( const proc_data_t& d, player_t* t, action_state_t* s, proc_trigger_type_e type ) override
    {
      if ( tiny_abomination_cb_t::frost_two_hand_cast( s ) )
        main->trigger( d, t, s, type );
    }
  };
  auto* landed = new special_effect_t( effect );
  landed->proc_flags_  = PF_MELEE_ABILITY;
  landed->proc_flags2_ = PF2_LANDED;
  new frost_cast_landing_cb_t( *landed, cb );
}

// Blazefury Medallion
// 243988 Driver
// 243991 Damage spell
void item::blazefury_medallion( special_effect_t& effect )
{
  struct blazefury_medallion_t : public generic_proc_t
  {
    blazefury_medallion_t( const special_effect_t& effect )
      : generic_proc_t( effect, "blazefury_medallion", effect.driver()->effectN( 1 ).trigger() )
    {
    }
  };

  struct blazefury_medallion_cb_t : public dbc_proc_callback_t
  {
    action_t* damage;
    double base_damage;

    blazefury_medallion_cb_t( const special_effect_t& e, action_t* a ) :
      dbc_proc_callback_t( e.player, e ),
      damage( a ),
      base_damage( e.driver()->effectN( 1 ).trigger()->effectN( 1 ).average( e.item ) )
    {
    }

    void execute( const spell_data_t*, player_t* t, action_state_t* s ) override
    {
      if ( s->action->result_is_hit( s->result ) )
      {
        // Currently only uses MH weapon speed, not the speed of the triggering weapon
        // Leaving this in a CB handler just in case this changes at some point via hotfix
        // TOCHECK -- Unclear if this uses equipped weapon speed for Feral or not
        double speed_mod = ( listener->main_hand_weapon.type == WEAPON_NONE ? 2.0 :
                             listener->main_hand_weapon.swing_time.total_seconds() );
        damage->execute_on_target( t, base_damage * speed_mod );
      }
    }
  };

  // if your autoattacks happen to be aoe, this will apply to all targets hit
  effect.proc_flags2_ = PF2_ALL_HIT;

  auto damage = create_proc_action<blazefury_medallion_t>( "blazefury_medallion", effect );
  new blazefury_medallion_cb_t( effect, damage );
}

void item::rune_of_reorigination( special_effect_t& effect )
{
  struct rune_of_reorigination_callback_t : public dbc_proc_callback_t
  {
    enum
    {
      BUFF_CRIT = 0,
      BUFF_HASTE,
      BUFF_MASTERY
    };

    stat_buff_t* buff;

    rune_of_reorigination_callback_t( const special_effect_t& data ) :
      dbc_proc_callback_t( data.item -> player, data )
    {
      buff = static_cast< stat_buff_t* >( effect.custom_buff );
    }

    void execute( const spell_data_t*, player_t*, action_state_t* ) override
    {
      // We can never allow this trinket to refresh, so force the trinket to
      // always expire, before we proc a new one.
      buff -> expire();

      // Determine highest stat based on rating multipliered stats
      double chr = listener->composite_melee_haste_rating();
      if ( listener->sim->scaling->scale_stat == STAT_HASTE_RATING )
        chr -= listener->sim->scaling->scale_value * listener->composite_rating_multiplier( RATING_MELEE_HASTE );

      double ccr = listener->composite_melee_crit_rating();
      if ( listener->sim->scaling->scale_stat == STAT_CRIT_RATING )
        ccr -= listener->sim->scaling->scale_value * listener->composite_rating_multiplier( RATING_MELEE_CRIT );

      double cmr = listener->composite_mastery_rating();
      if ( listener->sim->scaling->scale_stat == STAT_MASTERY_RATING )
        cmr -= listener->sim->scaling->scale_value * listener->composite_rating_multiplier( RATING_MASTERY );

      // Give un-multipliered stats so we don't double dip anywhere.
      chr /= listener->composite_rating_multiplier( RATING_MELEE_HASTE );
      ccr /= listener->composite_rating_multiplier( RATING_MELEE_CRIT );
      cmr /= listener->composite_rating_multiplier( RATING_MASTERY );

      if ( listener->sim->debug )
      {
        listener->sim->out_debug.printf( "%s rune_of_reorigination procs crit=%.0f haste=%.0f mastery=%.0f",
                                         listener->name(), ccr, chr, cmr );
      }

      if ( ccr >= chr )
      {
        // I choose you, crit
        if ( ccr >= cmr )
        {
          buff -> stats[ BUFF_CRIT    ].amount = 2 * ( chr + cmr );
          buff -> stats[ BUFF_HASTE   ].amount = -chr;
          buff -> stats[ BUFF_MASTERY ].amount = -cmr;
        }
        // I choose you, mastery
        else
        {
          buff -> stats[ BUFF_CRIT    ].amount = -ccr;
          buff -> stats[ BUFF_HASTE   ].amount = -chr;
          buff -> stats[ BUFF_MASTERY ].amount = 2 * ( ccr + chr );
        }
      }
      // I choose you, haste
      else if ( chr >= cmr )
      {
        buff -> stats[ BUFF_CRIT    ].amount = -ccr;
        buff -> stats[ BUFF_HASTE   ].amount = 2 * ( ccr + cmr );
        buff -> stats[ BUFF_MASTERY ].amount = -cmr;
      }
      // I choose you, mastery
      else
      {
        buff -> stats[ BUFF_CRIT    ].amount = -ccr;
        buff -> stats[ BUFF_HASTE   ].amount = -chr;
        buff -> stats[ BUFF_MASTERY ].amount = 2 * ( ccr + chr );
      }

      buff -> trigger();
    }
  };

  maintenance_check( 502 );

  const spell_data_t* spell = effect.item -> player -> find_spell( 139120 );

  auto buff_name = util::tokenize_fn( spell -> name_cstr() );

  stat_buff_t* buff = make_buff<stat_buff_t>( effect.item -> player, buff_name, spell, effect.item );
  buff->add_stat( STAT_CRIT_RATING, 0 )
      ->add_stat( STAT_HASTE_RATING, 0 )
      ->add_stat( STAT_MASTERY_RATING, 0 )
      ->set_activated( false );

  effect.custom_buff  = buff;

  new rune_of_reorigination_callback_t( effect );
}

void item::spark_of_zandalar( special_effect_t& effect )
{
  maintenance_check( 502 );

  const spell_data_t* buff = effect.item -> player -> find_spell( 138960 );

  auto buff_name = util::tokenize_fn( buff -> name_cstr() );

  stat_buff_t* b = make_buff<stat_buff_t>( effect.item -> player, buff_name, buff, effect.item );

  effect.custom_buff = b;

  struct spark_of_zandalar_callback_t : public dbc_proc_callback_t
  {
    buff_t*      sparks;
    stat_buff_t* buff;

    spark_of_zandalar_callback_t( const special_effect_t& data ) :
      dbc_proc_callback_t( *data.item, data ), buff(nullptr)
    {
      const spell_data_t* spell = listener -> find_spell( 138958 );
      sparks = make_buff( listener, "zandalari_spark_driver", spell, data.item )
               ->set_quiet( true );
    }

    void execute( const spell_data_t*, player_t*, action_state_t* ) override
    {
      sparks -> trigger();

      if ( sparks -> check() == sparks -> max_stack() )
      {
        sparks -> expire();
        proc_buff -> trigger();
      }
    }
  };

  new spark_of_zandalar_callback_t( effect );
}

void item::unerring_vision_of_leishen( special_effect_t& effect )
{
  struct perfect_aim_buff_t : public buff_t
  {
    perfect_aim_buff_t( player_t* p ) :
      buff_t( p, "perfect_aim", p -> find_spell( 138963 ) )
    {
      set_activated( false );
    }

    void execute( int stacks, double value, timespan_t duration ) override
    {
      if ( current_stack == 0 )
      {
        player -> current.spell_crit_chance  += data().effectN( 1 ).percent();
        player -> current.attack_crit_chance += data().effectN( 1 ).percent();
        player -> invalidate_cache( CACHE_CRIT_CHANCE );
      }

      buff_t::execute( stacks, value, duration );
    }

    void expire_override( int expiration_stacks, timespan_t remaining_duration ) override
    {
      buff_t::expire_override( expiration_stacks, remaining_duration );

      player -> current.spell_crit_chance  -= data().effectN( 1 ).percent();
      player -> current.attack_crit_chance -= data().effectN( 1 ).percent();
      player -> invalidate_cache( CACHE_CRIT_CHANCE );
    }
  };

  struct unerring_vision_of_leishen_callback_t : public dbc_proc_callback_t
  {
    unerring_vision_of_leishen_callback_t( const special_effect_t& data ) :
      dbc_proc_callback_t( data.item -> player, data )
    { }

    void initialize() override
    {
      dbc_proc_callback_t::initialize();

      // Warlocks have a (hidden?) 0.6 modifier, not showing in DBCs.
      if ( listener -> type == WARLOCK )
        rppm -> set_modifier( rppm -> get_modifier() * 0.6 );
    }
  };

  maintenance_check( 502 );

  effect.proc_flags2_ = PF2_ALL_HIT;
  effect.custom_buff  = new perfect_aim_buff_t( effect.item -> player );

  new unerring_vision_of_leishen_callback_t( effect );
}

void item::skeers_bloodsoaked_talisman( special_effect_t& effect )
{
  maintenance_check( 528 );

  const spell_data_t* driver = effect.item -> player -> find_spell( effect.spell_id );
  const spell_data_t* spell = driver -> effectN( 1 ).trigger();
  // Aura is hidden, thre's no linkage in spell data actual
  const spell_data_t* buff = effect.item -> player -> find_spell( 146293 );

  auto buff_name = util::tokenize_fn( buff -> name_cstr() );

  // Require a damaging result, instead of any harmful spell hit
  effect.proc_flags2_ = PF2_ALL_HIT;

  stat_buff_t* b = make_buff<stat_buff_t>( effect.item -> player, buff_name, buff, effect.item );
  b->add_stat( STAT_CRIT_RATING, spell -> effectN( 1 ).average( effect.item ) )
      ->set_tick_behavior( buff_tick_behavior::CLIP )
      ->set_period( spell -> effectN( 1 ).period() )
      ->set_duration( spell -> duration() );

  effect.custom_buff = b;

  new dbc_proc_callback_t( effect.item -> player, effect );
}

void item::blackiron_micro_crucible( special_effect_t& effect )
{
  maintenance_check( 528 );

  const spell_data_t* driver = effect.item -> player -> find_spell( effect.spell_id );
  const spell_data_t* spell = driver -> effectN( 1 ).trigger();

  auto buff_name = util::tokenize_fn( spell -> name_cstr() );

  // Require a damaging result, instead of any harmful spell hit
  effect.proc_flags2_ = PF2_ALL_HIT;

  stat_buff_t* b = make_buff<stat_buff_t>( effect.item -> player, buff_name, spell, effect.item );
  b->add_stat( STAT_MASTERY_RATING, spell -> effectN( 1 ).average( effect.item ) )
      ->set_max_stack( 20 ) // Hardcoded for now - spell->max_stacks() returns 0
      ->set_tick_behavior( buff_tick_behavior::CLIP )
      ->set_period( spell -> effectN( 1 ).period() )
      ->set_duration( spell -> duration() );

  effect.custom_buff = b;

  new dbc_proc_callback_t( effect.item -> player, effect );
}

void item::humming_blackiron_trigger( special_effect_t& effect )
{
  maintenance_check( 528 );

  const spell_data_t* driver = effect.item -> player -> find_spell( effect.spell_id );
  const spell_data_t* spell = driver -> effectN( 1 ).trigger();

  auto buff_name = util::tokenize_fn( spell -> name_cstr() );

  // Require a damaging result, instead of any harmful spell hit
  effect.proc_flags2_ = PF2_ALL_HIT;

  stat_buff_t* b = make_buff<stat_buff_t>( effect.item -> player, buff_name, spell, effect.item );
  b->add_stat( STAT_CRIT_RATING, spell -> effectN( 1 ).average( effect.item ) )
      ->set_max_stack( 20 ) // Hardcoded for now - spell->max_stacks() returns 0
      ->set_tick_behavior( buff_tick_behavior::CLIP )
      ->set_period( spell -> effectN( 1 ).period() )
      ->set_duration( spell -> duration() );

  effect.custom_buff = b;

  new dbc_proc_callback_t( effect.item -> player, effect );
}

void item::darkmoon_card_greatness( special_effect_t& effect )
{
  struct darkmoon_card_greatness_callback : public dbc_proc_callback_t
  {
    stat_buff_t* buff_str;
    stat_buff_t* buff_agi;
    stat_buff_t* buff_int;
    stat_buff_t* buff_spi;

    darkmoon_card_greatness_callback( const item_t* i, const special_effect_t& data ) :
      dbc_proc_callback_t( i -> player, data )
    {
      struct common_buff_t : public stat_buff_t
      {
        common_buff_t( player_t* p, const item_t* i, const std::string& n, stat_e stat, int id ) :
          stat_buff_t ( p, "deathbringers_will_" + n, p -> find_spell( id ) )
        {
          add_stat( stat, p -> find_spell( id ) -> effectN( 1 ).average( *i ) );
        }
      };

      buff_str = make_buff<common_buff_t>( listener, i, "str", STAT_STRENGTH, 60235 );
      buff_agi = make_buff<common_buff_t>( listener, i, "agi", STAT_AGILITY, 60235 );
      buff_int = make_buff<common_buff_t>( listener, i, "int", STAT_INTELLECT, 60235 );
      buff_spi = make_buff<common_buff_t>( listener, i, "spi", STAT_SPIRIT, 60235 );
    }

    void execute( const spell_data_t*, player_t*, action_state_t* ) override
    {
      double str = listener->strength();
      double agi = listener->agility();
      double inte = listener->intellect();
      double spi = listener->spirit();

      if ( str > agi )
      {
        if ( str > inte )
        {
          if ( str > spi )
            buff_str -> trigger();
          else
            buff_spi -> trigger();
        }
        else
        {
          if ( inte > spi )
            buff_int -> trigger();
          else
            buff_spi -> trigger();
        }
      }
      else
      {
        if ( agi > inte )
        {
          if ( agi > spi )
            buff_agi -> trigger();
          else
            buff_spi -> trigger();
        }
        else
        {
          if ( inte > spi )
            buff_int -> trigger();
          else
            buff_spi -> trigger();
        }
      }
    }
  };

  effect.proc_flags2_ = PF2_ALL_HIT;

  new darkmoon_card_greatness_callback( effect.item, effect );
}

void item::vial_of_shadows( special_effect_t& effect )
{
  // TODO: Verify this scales by item level correctly.
  struct lightning_strike_t : public attack_t
  {
    lightning_strike_t( const special_effect_t& effect ) :
      attack_t( "lightning_strike_vial", effect.player, effect.player -> find_spell( 109724 ) )
    {
      background = may_crit = true;
      callbacks = false;

      base_dd_min = base_dd_max = effect.driver() -> effectN( 1 ).average( effect.item );
      switch ( effect.driver() -> id() )
      {
        case 109725: attack_power_mod.direct = 0.339; break;
        case 107995: attack_power_mod.direct = 0.300; break;
        case 109722: attack_power_mod.direct = 0.266; break;
        default: assert( false ); break;
      }
    }
  };

  // Call the proc _vial so it doesn't conflict with the legendary meta gem.
  action_t* action = effect.player -> find_action( "lightning_strike_vial" );
  if ( ! action )
  {
    action = effect.player -> create_proc_action( "lightning_strike_vial", effect );
  }

  if ( ! action )
  {
    action = new lightning_strike_t( effect );
  }

  effect.execute_action = action;

  new dbc_proc_callback_t( effect.player, effect );
}

void item::cunning_of_the_cruel( special_effect_t& effect )
{
  // TODO: Verify this matches in-game.
  struct shadowbolt_volley_t : public spell_t
  {
    shadowbolt_volley_t( const special_effect_t& effect ) :
      spell_t( "shadowbolt_volley", effect.player, effect.player -> find_spell( effect.driver() -> effectN( 1 ).trigger_spell_id() ) )
    {
      background = may_crit = true;
      callbacks = false;
      aoe = -1;
      radius = effect.player -> find_spell( effect.driver() -> effectN( 1 ).trigger_spell_id() ) -> effectN( 1 ).radius();
    }
  };

  action_t* action = effect.player -> find_action( "shadowbolt_volley" );
  if ( ! action )
  {
    action = effect.player -> create_proc_action( "shadowbolt_volley", effect );
  }

  if ( ! action )
  {
    action = new shadowbolt_volley_t( effect );
  }

  effect.execute_action = action;

  new dbc_proc_callback_t( effect.player, effect );
}

void item::deathbringers_will( special_effect_t& effect )
{
  struct deathbringers_will_callback : public dbc_proc_callback_t
  {
    stat_buff_t* str;
    stat_buff_t* agi;
    stat_buff_t* ap;
    stat_buff_t* crit;
    stat_buff_t* haste;

    std::array<stat_buff_t*, 3> procs;

    deathbringers_will_callback( const item_t* i, const special_effect_t& data ) :
      dbc_proc_callback_t( i -> player, data )
    {
      struct common_buff_t : public stat_buff_t
      {
        common_buff_t( player_t* p, const item_t* i, const std::string& n, stat_e stat, int id ) :
          stat_buff_t ( p, "deathbringers_will_" + n, p -> find_spell( id ) )
        {
          add_stat( stat, p -> find_spell( id ) -> effectN( 2 ).average( *i ) );
        }
      };

      str   = make_buff<common_buff_t>( listener, i, "str",   STAT_STRENGTH,     data.spell_id == 71562 ? 71561 : 71484 );
      agi   = make_buff<common_buff_t>( listener, i, "agi",   STAT_AGILITY,      data.spell_id == 71562 ? 71556 : 71485 );
      ap    = make_buff<common_buff_t>( listener, i, "ap",    STAT_ATTACK_POWER, data.spell_id == 71562 ? 71558 : 71486 );
      crit  = make_buff<common_buff_t>( listener, i, "crit",  STAT_CRIT_RATING,  data.spell_id == 71562 ? 71559 : 71491 );
      haste = make_buff<common_buff_t>( listener, i, "haste", STAT_HASTE_RATING, data.spell_id == 71562 ? 71560 : 71492 );

      switch( i -> player -> type )
      {
        case DRUID:    procs[ 0 ] = agi; procs[ 1 ] = haste; procs[ 2 ] =  str; break;
        case HUNTER:   procs[ 0 ] = agi; procs[ 1 ] = haste; procs[ 2 ] =   ap; break;
        case ROGUE:    procs[ 0 ] = agi; procs[ 1 ] = haste; procs[ 2 ] =   ap; break;
        default:       procs[ 0 ] = str; procs[ 1 ] = haste; procs[ 2 ] = crit; break;
      }
    }

    void execute( const spell_data_t*, player_t*, action_state_t* ) override
    {
      procs[ static_cast<int>( rng().real() * 3 ) ]->trigger();
    }
  };

  new deathbringers_will_callback( effect.item, effect );
}

void item::battering_talisman_trigger( special_effect_t& effect )
{
  maintenance_check( 528 );

  const spell_data_t* driver = effect.item -> player -> find_spell( effect.spell_id );
  const spell_data_t* spell = driver -> effectN( 1 ).trigger();
  const spell_data_t* stacks = effect.item -> player -> find_spell( 146293 );

  auto buff_name = util::tokenize_fn( spell -> name_cstr() );

  // Require a damaging result, instead of any harmful spell hit
  effect.proc_flags2_ = PF2_ALL_HIT;

  stat_buff_t* b = make_buff<stat_buff_t>( effect.item -> player, buff_name, spell, effect.item );
  b->add_stat( STAT_HASTE_RATING, spell -> effectN( 1 ).average( effect.item ) )
      ->set_max_stack( stacks -> max_stacks() )
      ->set_tick_behavior( buff_tick_behavior::CLIP )
      ->set_period( spell -> effectN( 1 ).period() )
      ->set_duration( spell -> duration() );

  effect.custom_buff = b;

  new dbc_proc_callback_t( effect.item -> player, effect );
}

void item::forgemasters_insignia( special_effect_t& effect )
{
  maintenance_check( 528 );

  const spell_data_t* driver = effect.item -> player -> find_spell( effect.spell_id );
  const spell_data_t* spell = driver -> effectN( 1 ).trigger();

  auto buff_name = util::tokenize_fn( spell -> name_cstr() );

  // Require a damaging result, instead of any harmful spell hit
  effect.proc_flags2_ = PF2_ALL_HIT;

  stat_buff_t* b = make_buff<stat_buff_t>( effect.item -> player, buff_name, spell, effect.item );
  b->add_stat( STAT_MASTERY_RATING, spell -> effectN( 1 ).average( effect.item ) )
      ->set_max_stack( 20 ) // Hardcoded for now - spell->max_stacks() returns 0
      ->set_tick_behavior( buff_tick_behavior::CLIP )
      ->set_period( spell -> effectN( 1 ).period() )
      ->set_duration( spell -> duration() );

  effect.custom_buff = b;

  new dbc_proc_callback_t( effect.item -> player, effect );
}

void item::autorepairing_autoclave( special_effect_t& effect )
{
  maintenance_check( 528 );

  const spell_data_t* driver = effect.item -> player -> find_spell( effect.spell_id );
  const spell_data_t* spell = driver -> effectN( 1 ).trigger();

  auto buff_name = util::tokenize_fn( spell -> name_cstr() );

  // Require a damaging result, instead of any harmful spell hit
  effect.proc_flags2_ = PF2_ALL_HIT;

  stat_buff_t* b = make_buff<stat_buff_t>( effect.item -> player, buff_name, spell, effect.item );
  b->add_stat( STAT_HASTE_RATING, spell -> effectN( 1 ).average( effect.item ) )
      ->set_max_stack( 20 ) // Hardcoded for now - spell->max_stacks() returns 0
      ->set_tick_behavior( buff_tick_behavior::CLIP )
      ->set_period( spell -> effectN( 1 ).period() )
      ->set_duration( spell -> duration() );

  effect.custom_buff = b;

  new dbc_proc_callback_t( effect.item -> player, effect );
}

void item::spellbound_runic_band( special_effect_t& effect )
{
  maintenance_check( 528 );

  player_t* p = effect.item -> player;
  const spell_data_t* driver = p -> find_spell( effect.spell_id );
  buff_t* buff = nullptr;

  // BracketSim, 5 Nov 2026: the buff spells (177175 Strength, 177172 Agility, 177176 Intellect) are not in this client's
  // data, so the buff was built from nothing and did nothing. Built by hand: "Increases Strength by 15% for 10 sec" by its
  // tooltip, but the author's level 50 Fury log (Spellbound Runic Band of Elemental Power, item level 17) measures +13.46%:
  // attack power 379 -> 430 for exactly 10.0 sec (23:36:59.552 -> 23:37:09.565). Where the two disagree the lower is used
  // (the author, 1 Nov). Agility and Intellect assumed the same - not measured.
  // 6 Nov 2026: the author's character sheet settles it - Strength 325 -> 374 with the buff (+15.08%; attack power also has a
  // part that is not Strength, which is why it rose less). The tooltip's 15% is used (the lower of 15 and 15.08).
  const double greater_pct = 0.15;
  stat_pct_buff_type pct_type = STAT_PCT_BUFF_STRENGTH;
  unsigned shown_id = 177175;
  switch( p -> convert_hybrid_stat( STAT_STR_AGI_INT ) )
  {
    case STAT_STRENGTH:  pct_type = STAT_PCT_BUFF_STRENGTH;  shown_id = 177175; break;
    case STAT_AGILITY:   pct_type = STAT_PCT_BUFF_AGILITY;   shown_id = 177172; break;
    case STAT_INTELLECT: pct_type = STAT_PCT_BUFF_INTELLECT; shown_id = 177176; break;
    default: break;
  }
  if ( p->find_spell( shown_id )->ok() )
    buff = create_buff<buff_t>( p, p->find_spell( shown_id ) )->set_pct_buff_type_from_data( true );
  else
    buff = create_buff<buff_t>( p, "archmages_greater_incandescence" )
             ->set_duration( timespan_t::from_seconds( 10 ) )
             ->set_default_value( greater_pct )
             ->set_pct_buff_type( pct_type );

  effect.ppm_ = -1.0 * driver -> real_ppm();
  effect.custom_buff = buff;
  effect.type = SPECIAL_EFFECT_EQUIP;

  new dbc_proc_callback_t( p, effect );
}

void item::spellbound_solium_band( special_effect_t& effect )
{
  maintenance_check( 528 );

  player_t* p = effect.item -> player;
  const spell_data_t* driver = p -> find_spell( effect.spell_id );
  buff_t* buff = nullptr;

  //Need to test which procs on off-spec rings, assume correct proc for now.
  switch( p -> convert_hybrid_stat( STAT_STR_AGI_INT ) )
  {
    case STAT_STRENGTH:
      buff = create_buff<buff_t>( p, p->find_spell( 177160 ) )
        ->set_pct_buff_type_from_data( true );
      break;
    case STAT_AGILITY:
      buff = create_buff<buff_t>( p, p->find_spell( 177161 ) )
        ->set_pct_buff_type_from_data( true );
      break;
    case STAT_INTELLECT:
      buff = create_buff<buff_t>( p, p->find_spell( 177159 ) )
        ->set_pct_buff_type_from_data( true );
      break;
    default:
      break;
  }

  effect.ppm_ = -1.0 * driver -> real_ppm();
  effect.custom_buff = buff;
  effect.type = SPECIAL_EFFECT_EQUIP;

  new dbc_proc_callback_t( p, effect );
}

void item::gronntooth_war_horn( special_effect_t& effect )
{
  stat_buff_t* buff =
    make_buff<stat_buff_t>( effect.player, "demonbane", effect.driver()->effectN( 1 ).trigger(), effect.item );
  effect.custom_buff = buff;
  effect.player->register_creature_type_buff( buff );

  new dbc_proc_callback_t( effect.item, effect );
}

void item::infallible_tracking_charm( special_effect_t& effect )
{
  effect.custom_buff =
    make_buff( effect.player, "cleansing_flame", effect.driver()->effectN( 1 ).trigger(), effect.item );
  effect.execute_action = new spell_t( "cleansing_flame", effect.player, effect.driver()->effectN( 1 ).trigger() );

  effect.execute_action->background = true;
  effect.execute_action->item = effect.item;
  effect.execute_action->base_dd_min = effect.execute_action->base_dd_max =
    effect.execute_action->data().effectN( 1 ).average( effect.item );

  effect.rppm_scale_ = RPPM_HASTE;

  effect.player->register_creature_type_buff( effect.custom_buff );

  new dbc_proc_callback_t( effect.item, effect );
}

void item::orb_of_voidsight( special_effect_t& effect )
{
  stat_buff_t* buff =
    make_buff<stat_buff_t>( effect.player, "voidsight", effect.driver()->effectN( 1 ).trigger(), effect.item );
  effect.custom_buff = buff;
  effect.player->register_creature_type_buff( buff );

  new dbc_proc_callback_t( effect.item, effect );
}

void item::witherbarks_branch( special_effect_t& effect )
{
  struct aqueous_dowsing_t : public buff_t
  {
    int custom_tick;
    stat_buff_t* stat_buff;

    aqueous_dowsing_t( const actor_pair_t& p, const special_effect_t& e )
      : buff_t( p, "aqueous_dowsing", e.driver() ), custom_tick( 0 )
    {
      set_quiet( true );
      set_cooldown( 0_ms );
      set_can_cancel( false );

      stat_buff = make_buff<stat_buff_t>( e.player, "aqueous_enrichment", e.player->find_spell( 429262 ), e.item );

      set_stack_change_callback( [ this ]( buff_t*, int, int n ) {
        if ( n )
        {
          custom_tick = 0;
          make_event( player->sim, player->dragonflight_opts.witherbarks_branch_timing[ custom_tick ], [ this ]() {
            custom_tick_callback();
          } );
        }
      } );
    }

    void custom_tick_callback()
    {
      if ( !check() )
        return;

      stat_buff->trigger();

      if ( custom_tick < 2 )
        make_event( player->sim, player->dragonflight_opts.witherbarks_branch_timing[ ++custom_tick ], [ this ]() {
          custom_tick_callback();
        } );
    }
  };

  effect.custom_buff = new aqueous_dowsing_t( effect.player, effect );
  effect.stat = STAT_MASTERY_RATING;
}

void item::black_blood_of_yshaarj( special_effect_t& effect )
{
  maintenance_check( 528 );

  const spell_data_t* driver = effect.item -> player -> find_spell( effect.spell_id );
  const spell_data_t* ticker = driver -> effectN( 1 ).trigger();
  const spell_data_t* buff = effect.item -> player -> find_spell( 146202 );

  auto buff_name = util::tokenize_fn( buff -> name_cstr() );

  stat_buff_t* b = make_buff<stat_buff_t>( effect.item -> player, buff_name, buff, effect.item );
  b->add_stat( STAT_INTELLECT, ticker -> effectN( 1 ).average( effect.item ) )
      ->set_tick_behavior( buff_tick_behavior::CLIP )
      ->set_period( ticker -> effectN( 1 ).period() )
      ->set_duration( ticker -> duration () );

  effect.custom_buff = b;

  new dbc_proc_callback_t( effect.item -> player, effect );
}

/*
 * DRAGONSPINE TROPHY (28830, driver 34774) - BracketSim, 29 September 2026.
 *
 * The modern driver says Proc Chance 100% with a 20 second internal cooldown, so the engine procced it on the first
 * hit after every cooldown: 14.5 procs and 47.7% uptime at level 35 Survival, against a hard ceiling of 50%. A 30s
 * player: "basically capped at 40% max uptime". wowsims (tbc sim/common/melee_trinkets.go) model it as
 * 1.0 PPM on melee and ranged hits, weapon specials included, behind the 20 second cooldown - that is the rate here,
 * old-style PPM (per hit, scaled by the hitting weapon's speed) as for the other legacy chance-on-hit effects.
 */
/*
 * HOUNDMASTER'S WEAPONS (470629: Magma-Shot Boomstick 231454, Houndmaster's Bow 231393) - BracketSim, 4 Oct 2026.
 *
 * "Your ranged attacks have a chance to deal an additional N Physical damage to Beasts." Registered as a plain
 * 470630Trigger it fired on every target, a humanoid dummy included (56 DPS at 30 that no fight against a non-beast
 * gives). The condition is the target's creature type, as upstream does for Demonsbane: pick Beast in Target Type.
 */
void item::houndmasters_weapons( special_effect_t& effect )
{
  struct beasts_only_cb_t : public dbc_proc_callback_t
  {
    beasts_only_cb_t( const special_effect_t& e ) : dbc_proc_callback_t( e.player, e ) {}
    void trigger( const proc_data_t& data, player_t* target, action_state_t* state, proc_trigger_type_e type ) override
    {
      player_t* t = state && state->target ? state->target : target;
      if ( !t || t->race != RACE_BEAST )
        return;
      dbc_proc_callback_t::trigger( data, target, state, type );
    }
  };
  effect.execute_action = create_proc_action<generic_proc_t>( "beast_slaying", effect, "beast_slaying", 470630 );
  new beasts_only_cb_t( effect );
}

void item::dragonspine_trophy( special_effect_t& effect )
{
  effect.proc_flags_  = PF_MELEE | PF_MELEE_ABILITY | PF_RANGED | PF_RANGED_ABILITY;
  effect.proc_flags2_ = PF2_ALL_HIT;
  effect.ppm_         = 1.0;
  chance_on_hit( effect );
}

/*
 * PENDANT OF THE VIOLET EYE (29601) AND METEORITE CRYSTAL (64999) - BracketSim, 29 September 2026.
 *
 * Use: for 20 seconds, every spell or ability used adds one stack of Versatility (Enlightenment 35095 /
 * Meteoric Inspiration 65000, 20 stacks); every stack goes when the 20 seconds end. The generic use handler
 * triggered the STACK aura directly - one stack per use - and that aura has no duration of its own, so the
 * stacks never went away: a level-35 Affliction warlock sat at 1, then 2, then 3 stacks all fight. In game it
 * is up to 20 stacks for 20 seconds every two minutes.
 *
 * 3 Oct 2026: ONE STACK PER CAST, NOT PER HIT. Read off two of the author's raid logs (27/28 Sep, 2,000+ stack events,
 * five players): a Frost mage, a Disc priest, a Fury warrior and an Evoker each gained exactly one stack per
 * SPELL_CAST_SUCCESS - Whirlwind's many hits one stack, Ice Barrier/Blink/Obsidian Scales/Charge one each, no-mana
 * abilities included - while item uses (potions, Healthstone, the other trinket) gave none. The per-hit rule below
 * this gave Shadow no stack from most casts and a multi-hit spell several; a 30 Shadow peaked at ~9.
 * Two exceptions, both from the game:
 *   - Devourer's Void Ray: one stack per beam TICK (0 to 20 in 2.3 seconds in the log), on top of its cast.
 *   - Shadow's Void Volley (1242173): none. Its cast hits nobody itself (a dummy; the bolts are separate triggered
 *     spells) - a level-30 Shadow player (3 Oct) got one stack from three Volleys.
 * Channel ticks otherwise give nothing (Ray of Frost, Penance: cast only).
 */
namespace
{
/* A cast that gives a stack: a spell or ability (spell id set - not variable/wait/auto-attack/potion lines), not an
 * item use, not Void Volley. Comes through player_t::callbacks_on_cast, which every foreground action reaches - the
 * proc system missed abilities that switch procs off (Assassination's Mutilate: 3 stacks a window instead of 14). */
bool stack_per_cast_counts( const action_t* a )
{
  if ( !a || a->item || a->data().id() == 0 )
    return false;
  if ( a->data().id() == 1242173 )  // Void Volley
    return false;
  return true;
}

// Devourer's Void Ray ticks: background spell hits, so they come through the proc system.
struct void_ray_tick_stack_cb_t : public dbc_proc_callback_t
{
  void_ray_tick_stack_cb_t( player_t* p, const special_effect_t& e ) : dbc_proc_callback_t( p, e ) { }

  void trigger( const proc_data_t& data, player_t* target, action_state_t* state,
                proc_trigger_type_e type ) override
  {
    // Only the ray cast OUTSIDE Metamorphosis stacks (void_ray_tick); in-game, Meta's ticks (void_ray_tick_meta) do not.
    if ( !state || !state->action || state->action->name_str != "void_ray_tick" )
      return;
    dbc_proc_callback_t::trigger( data, target, state, type );
  }
};
}  // namespace

void item::stack_per_cast_use( special_effect_t& effect )
{
  player_t* p = effect.player;
  const spell_data_t* use = effect.driver();
  const spell_data_t* stack_spell = use->effectN( 1 ).trigger();
  if ( !stack_spell || !stack_spell->ok() )
    return;

  auto stacks = make_buff<stat_buff_t>( p, util::tokenize_fn( stack_spell->name_cstr() ), stack_spell, effect.item );

  auto window = make_buff( p, util::tokenize_fn( use->name_cstr() ) + "_use", use, effect.item );
  window->set_cooldown( 0_ms )
      ->set_duration( use->duration() )
      ->set_stack_change_callback( [ stacks ]( buff_t*, int, int n ) {
        if ( n == 0 )
          stacks->expire();
      } );

  p->callbacks_on_cast.emplace_back( [ window, stacks ]( action_t* a ) {
    if ( !window->check() || !stack_per_cast_counts( a ) )
      return;
    if ( a->sim->log )
      a->sim->print_log( "{} {} stack from {}", *a->player, stacks->name_str, a->name_str );
    stacks->trigger();
  } );

  if ( p->type == DEMON_HUNTER )
  {
    // No item on the driver: with one, the callback reads the trinket's 2-minute USE cooldown as an internal
    // cooldown and stacks once per window (measured: max 1 stack). The stack buff carries the item's scaling.
    auto driver = new special_effect_t( p );
    driver->name_str     = util::tokenize_fn( stack_spell->name_cstr() ) + "_tick_driver";
    driver->type         = SPECIAL_EFFECT_EQUIP;
    driver->source       = SPECIAL_EFFECT_SOURCE_ITEM;
    driver->spell_id     = use->id();
    driver->cooldown_    = 0_ms;
    driver->proc_chance_ = 1.0;
    // Hostile only: with the helpful flags a Devourer looped forever at one instant (the stack gain re-fed a
    // helpful event).
    driver->proc_flags_  = PF_MAGIC_SPELL | PF_NONE_HARMFUL;
    driver->proc_flags2_ = PF2_ALL_HIT;
    driver->custom_buff  = stacks;
    p->special_effects.push_back( driver );
    auto cb = new void_ray_tick_stack_cb_t( p, *driver );
    cb->activate_with_buff( window );
  }

  effect.custom_buff = window;
}

/* The Black Book 19337 (use 23720, 24 Nov 2026): effect #1 is Modify Attack Power with Target: Active Pet (5).
 * The generic use code read it as the warlock's own attack power (worth nothing to a warlock). The attack power goes
 * to the summoned pet (not guardians) for the use's 30 s; the player keeps a 0-attack-power marker buff for the window. */
void item::blessing_of_the_black_book( special_effect_t& effect )
{
  player_t* p = effect.player;
  const spell_data_t* use = effect.driver();
  double amount = effect.item ? use->effectN( 1 ).average( effect.item ) : use->effectN( 1 ).average( p );

  std::vector<buff_t*> pet_buffs;
  for ( pet_t* pet : p->pet_list )
  {
    if ( pet->type != PLAYER_PET )
      continue;
    auto b = make_buff( pet, "blessing_of_the_black_book", use, effect.item );
    b->set_cooldown( 0_ms )->set_default_value( amount )->add_invalidate( CACHE_ATTACK_POWER );
    pet->owner_item_attack_power = b;
    pet_buffs.push_back( b );
  }

  // The player keeps the 30 s buff the rotation lines trinkets up by (trinket.N.has_use_buff / proc.any_dps.duration
  // read a stat buff), carrying 0 attack power: the same timing as before the fix, the value only on the pet.
  auto window = make_buff<stat_buff_t>( p, "blessing_of_the_black_book", use, effect.item );
  window->stats.clear();
  window->add_stat( STAT_ATTACK_POWER, 0 );
  window->set_cooldown( 0_ms );
  window->set_stack_change_callback( [ pet_buffs ]( buff_t*, int, int n ) {
    for ( buff_t* b : pet_buffs )
    {
      if ( n == 0 )
        b->expire();
      else if ( !b->player->is_sleeping() )
        b->trigger();
    }
  } );

  effect.custom_buff = window;
}

struct flurry_of_xuen_melee_t : public melee_attack_t
{
  flurry_of_xuen_melee_t( player_t* player ) :
    melee_attack_t( "flurry_of_xuen", player, player -> find_spell( 147891 ) )
  {
    background = true;
    proc = false;
    aoe = 5;
    special = may_miss = may_parry = may_block = may_dodge = may_crit = true;
  }
};

struct flurry_of_xuen_ranged_t : public ranged_attack_t
{
  flurry_of_xuen_ranged_t( player_t* player ) :
    ranged_attack_t( "flurry_of_xuen", player, player -> find_spell( 147891 ) )
  {
    // TODO: check attack_power_mod.direct = data().extra_coeff();
    background = true;
    proc = false;
    aoe = 5;
    special = may_miss = may_parry = may_block = may_dodge = may_crit = true;
  }
};

struct flurry_of_xuen_driver_t : public attack_t
{
  action_t* ac;

  flurry_of_xuen_driver_t( player_t* player, action_t* action = nullptr ) :
    attack_t( "flurry_of_xuen_driver", player, player -> find_spell( 146194 ) ),
    ac( nullptr )
  {
    hasted_ticks = may_crit = may_miss = may_dodge = may_parry = callbacks = false;
    proc = background = dual = true;

    if ( ! action )
    {
      if ( player -> type == HUNTER )
        ac = new flurry_of_xuen_ranged_t( player );
      else
        ac = new flurry_of_xuen_melee_t( player );
    }
    else
      ac = action;
  }

  // Don't use tick action here, so we can get class specific snapshotting, if
  // there is a custom proc action crated. Hack and workaround and ugly.
  void tick( dot_t* ) override
  {
    if ( ac )
      ac -> schedule_execute();

    player -> trigger_ready();
  }
};

struct flurry_of_xuen_cb_t : public dbc_proc_callback_t
{
  flurry_of_xuen_cb_t( player_t* p, const special_effect_t& effect ) :
    dbc_proc_callback_t( p, effect )
  { }

  void trigger( const proc_data_t& data, player_t* t, action_state_t* s, proc_trigger_type_e type ) override
  {
    // Flurry of Xuen, and Lightning Strike cannot proc Flurry of Xuen
    if ( data.spell->id() == 147891 || data.spell->id() == 146194 || data.spell->id() == 137597 )
      return;

    dbc_proc_callback_t::trigger( data, t, s, type );
  }
};

void item::flurry_of_xuen( special_effect_t& effect )
{
  maintenance_check( 600 );

  if ( effect.item -> sim -> challenge_mode )
    return;

  if ( effect.item -> player -> level() >= 100 )
    return;

  player_t* p = effect.item -> player;
  effect.execute_action = new flurry_of_xuen_driver_t( p, p -> create_proc_action( effect.name(), effect ) );

  new flurry_of_xuen_cb_t( p, effect );
}

struct essence_of_yulon_t : public spell_t
{
  essence_of_yulon_t( player_t* p, const spell_data_t& driver ) :
    spell_t( "essence_of_yulon", p, p -> find_spell( 148008 ) )
  {
    background = may_crit = true;
    proc = false;
    aoe = 5;
    spell_power_mod.direct /= driver.duration().total_seconds() + 1;
  }
};

struct essence_of_yulon_driver_t : public spell_t
{
  essence_of_yulon_driver_t( player_t* player ) :
    spell_t( "essence_of_yulon", player, player -> find_spell( 146198 ) )
  {
    hasted_ticks = may_miss = may_dodge = may_parry = may_block = callbacks = may_crit = false;
    tick_zero = proc = background = dual = true;
    travel_speed = 0;

    tick_action = new essence_of_yulon_t( player, data() );
  }
};

struct essence_of_yulon_cb_t : public dbc_proc_callback_t
{

  essence_of_yulon_cb_t( player_t* p, const special_effect_t& effect ) :
    dbc_proc_callback_t( p, effect )
  { }

  void trigger( const proc_data_t& data, player_t* t, action_state_t* s, proc_trigger_type_e type ) override
  {
    if ( data.spell->id() == 148008 ) // dot direct damage ticks can't proc itself
      return;

    dbc_proc_callback_t::trigger( data, t, s, type );
  }
};

void item::essence_of_yulon( special_effect_t& effect )
{
  maintenance_check( 600 );

  if ( effect.item -> sim -> challenge_mode )
    return;

  if ( effect.item -> player -> level() >= 100 )
    return;

  player_t* p = effect.item -> player;

  effect.execute_action = new essence_of_yulon_driver_t( p );

  new essence_of_yulon_cb_t( p, effect );
}

void item::readiness( special_effect_t& effect )
{
  maintenance_check( 528 );

  struct cooldowns_t
  {
    specialization_e spec;
    std::array<const char*, 8> cooldowns;
  };

  static const cooldowns_t __cd[] =
  {
    // NOTE: Spells that trigger buffs must have the cooldown of their buffs removed if they have one, or this trinket may cause undesirable results.
    { ROGUE_ASSASSINATION, { "evasion", "vanish", "cloak_of_shadows", "vendetta", nullptr, nullptr } },
    { ROGUE_OUTLAW,        { "evasion", "adrenaline_rush", "cloak_of_shadows", "killing_spree", nullptr, nullptr } },
    { ROGUE_SUBTLETY,      { "evasion", "vanish", "cloak_of_shadows", "shadow_dance", nullptr, nullptr } },
    { SHAMAN_ENHANCEMENT,  { "earth_elemental_totem", "fire_elemental_totem", "shamanistic_rage", "ascendance", "feral_spirit", nullptr } },
    { DRUID_FERAL,         { "tigers_fury", "berserk", "barkskin", "survival_instincts", nullptr, nullptr, nullptr } },
    { DRUID_GUARDIAN,      { "might_of_ursoc", "berserk", "barkskin", "survival_instincts", nullptr, nullptr, nullptr } },
    { WARRIOR_FURY,        { "dragon_roar", "bladestorm", "shockwave", "avatar", "bloodbath", "recklessness", "storm_bolt", "heroic_leap" } },
    { WARRIOR_ARMS,        { "dragon_roar", "bladestorm", "shockwave", "avatar", "bloodbath", "recklessness", "storm_bolt", "heroic_leap" } },
    { WARRIOR_PROTECTION,  { "shield_wall", "demoralizing_shout", "last_stand", "recklessness", "heroic_leap", nullptr, nullptr } },
    { DEATH_KNIGHT_BLOOD,  { "antimagic_shell", "dancing_rune_weapon", "icebound_fortitude", "outbreak", "vampiric_blood", "bone_shield", nullptr } },
    { DEATH_KNIGHT_FROST,  { "antimagic_shell", "army_of_the_dead", "icebound_fortitude", "empower_rune_weapon", "outbreak", "pillar_of_frost", nullptr  } },
    { DEATH_KNIGHT_UNHOLY, { "antimagic_shell", "army_of_the_dead", "icebound_fortitude", "outbreak", "summon_gargoyle", nullptr } },
    { MONK_BREWMASTER,	   { "fortifying_brew", "guard", "zen_meditation", nullptr, nullptr, nullptr, nullptr } },
    { MONK_WINDWALKER,     { "energizing_brew", "fists_of_fury", "fortifying_brew", "zen_meditation", nullptr, nullptr, nullptr } },
    { PALADIN_PROTECTION,  { "ardent_defender", "avenging_wrath", "divine_protection", "divine_shield", "guardian_of_ancient_kings", nullptr } },
    { PALADIN_RETRIBUTION, { "avenging_wrath", "divine_protection", "divine_shield", "guardian_of_ancient_kings", nullptr, nullptr } },
    { HUNTER_BEAST_MASTERY,{ "camouflage", "feign_death", "disengage", "stampede", "rapid_fire", "bestial_wrath", nullptr } },
    { HUNTER_MARKSMANSHIP, { "camouflage", "feign_death", "disengage", "stampede", "rapid_fire", nullptr, nullptr } },
    { HUNTER_SURVIVAL,     { "black_arrow", "camouflage", "feign_death", "disengage", "stampede", "rapid_fire", nullptr } },
    { SPEC_NONE,           { nullptr } }
  };

  player_t* p = effect.item -> player;

  const spell_data_t* cdr_spell = p -> find_spell( effect.spell_id );
  const random_prop_data_t& budget = p -> dbc->random_property( effect.item -> item_level() );
  double cdr = 1.0 / ( 1.0 + budget.p_epic[ 0 ] * cdr_spell -> effectN( 1 ).m_coefficient() / 100.0 );

  if ( p -> level() > 90 )
  { // We have no clue how the trinket actually scales down with level. This will linearly decrease CDR until it hits .90 at level 100.
    double level_nerf = ( static_cast<double>( p -> level() - 90 ) / 10.0 );
    level_nerf = ( 1 - cdr ) * level_nerf;
    cdr += level_nerf;
    cdr = std::min( 0.90, cdr ); // The amount of CDR doesn't go above 90%, even at level 100.
  }

  const cooldowns_t* cd = &( __cd[ 0 ] );
  do
  {
    if ( p -> specialization() != cd -> spec )
    {
      cd++;
      continue;
    }

    for ( size_t i = 0; i < 7; i++ )
    {
      if ( cd -> cooldowns[ i ] == nullptr )
        break;

      auto action = p -> find_action( cd -> cooldowns[ i ] );
      if ( action != nullptr )
      {
        action -> base_recharge_multiplier *= cdr;
      }
    }

    break;
  } while ( cd -> spec != SPEC_NONE );
}

void item::amplification( special_effect_t& effect )
{
  effect.player->parse_passive_item_effect( effect.driver() );
}

void item::prismatic_prison_of_pride( special_effect_t& effect )
{
  // Disable Prismatic Prison of Pride stat proc (Int) for all roles but HEAL
  if ( effect.item -> player -> role != ROLE_HEAL )
    return;

  effect.type = SPECIAL_EFFECT_EQUIP;
  new dbc_proc_callback_t( effect.item, effect );
}

void item::purified_bindings_of_immerseus( special_effect_t& effect )
{
  // Disable Purified Bindings stat proc (Int) on healing roles
  if ( effect.item -> player -> role == ROLE_HEAL )
    return;

  effect.type = SPECIAL_EFFECT_EQUIP;
  new dbc_proc_callback_t( effect.item, effect );
}

void item::thoks_tail_tip( special_effect_t& effect )
{
  // Disable Thok's Tail Tip stat proc (Str) on healing roles
  if ( effect.item -> player -> role == ROLE_HEAL )
    return;

  effect.type = SPECIAL_EFFECT_EQUIP;
  new dbc_proc_callback_t( effect.item, effect );
}

template <typename T>
struct cleave_t : public T
{
  cleave_t( const item_t* item, const std::string& name, school_e s ) :
    T( name, item -> player )
  {
    this->callbacks = false;
    this->may_crit = false;
    this->may_glance = false;
    this->may_miss = true;
    this->special = true;
    this->proc = true;
    this->background = true;
    this->school = s;
    this->aoe = 5;
    if ( this->type == ACTION_ATTACK )
    {
      this->may_dodge = true;
      this->may_parry = true;
      this->may_block = true;
      this->ignores_armor = true;
    }
  }

  void init() override
  {
    T::init();

    this -> snapshot_flags = 0;
  }

  size_t available_targets( std::vector< player_t* >& tl ) const override
  {
    tl.clear();

    for ( size_t i = 0, actors = this -> sim -> target_non_sleeping_list.size(); i < actors; i++ )
    {
      player_t* t = this -> sim -> target_non_sleeping_list[ i ];

      if ( t -> is_enemy() && ( t != this -> target ) )
        tl.push_back( t );
    }

    return tl.size();
  }
};

void item::cleave( special_effect_t& effect )
{
  maintenance_check( 528 );

  struct cleave_callback_t : public dbc_proc_callback_t
  {
    cleave_t<spell_t>* cleave_spell;
    cleave_t<attack_t>* cleave_attack;

    cleave_callback_t( const special_effect_t& data ) :
      dbc_proc_callback_t( *data.item, data )
    {
      cleave_spell = new cleave_t<spell_t>( data.item, "cleave_spell", SCHOOL_NATURE );
      cleave_attack = new cleave_t<attack_t>( data.item, "cleave_attack", SCHOOL_PHYSICAL );

    }

    void execute( const spell_data_t*, player_t* t, action_state_t* s ) override
    {
      action_t* a = nullptr;

      if ( s->action->type == ACTION_ATTACK )
        a = cleave_attack;
      else if ( s->action->type == ACTION_SPELL )
        a = cleave_spell;
      // TODO: Heal

      if ( a )
      {
        a->base_dd_min = a->base_dd_max = s->result_amount;
        // Invalidate target cache if target changes
        if ( a->target != t )
          a->target_cache.is_valid = false;
        a->target = t;
        a -> schedule_execute();
      }
    }
  };

  player_t* p = effect.item -> player;
  const random_prop_data_t& budget = p -> dbc->random_property( effect.item -> item_level() );
  const spell_data_t* cleave_driver_spell = p -> find_spell( effect.spell_id );

  // Needs a damaging result
  effect.proc_flags2_ = PF2_ALL_HIT;
  effect.proc_chance_ = budget.p_epic[ 0 ] * cleave_driver_spell -> effectN( 1 ).m_coefficient() / 10000.0;

  if ( p -> level() > 90 )
  { // We have no clue how the trinket actually scales down with level. This will linearly decrease amplification until it hits 0 at level 100.
    double level_nerf = ( static_cast<double>( p -> level() ) - 90 ) / 10.0;
     effect.proc_chance_ *= 1 - level_nerf;
     effect.proc_chance_ = std::max( 0.01, effect.proc_chance_ ); // Cap it at 1%
  }

  new cleave_callback_t( effect );
}

// Spell 62459 is attached to several legacy Death Knight PvP gloves. Its DBC
// proc flags are broad (all hostile melee/spell impacts), while the spell-class
// mask that narrows it to Chains of Ice is not interpreted by the generic item
// proc builder. Generic initialization therefore fires 62458 from every attack,
// DoT and even other item procs, fabricating thousands of Runic Power.
//
// The live tooltip is explicit: "Your Chains of Ice ability now generates an
// additional 1 Runic Power." Keep the effect, but enforce that exact trigger
// and amount here instead of treating the raw proc row as a generic on-hit.
namespace chains_of_ice_runic_power
{
static constexpr unsigned CHAINS_OF_ICE_SPELL_ID = 45524;
static constexpr double BONUS_RUNIC_POWER = 1.0;

struct callback_t final : public dbc_proc_callback_t
{
  player_t* player;
  gain_t* gain;

  callback_t( const special_effect_t& effect )
    : dbc_proc_callback_t( effect.item, effect ),
      player( effect.player ),
      gain( effect.player->get_gain( "chains_of_ice_runic_power" ) )
  {}

  void trigger( const proc_data_t& source_data, player_t* target, action_state_t* state,
                proc_trigger_type_e type ) override
  {
    if ( !state || !state->action || state->action->data().id() != CHAINS_OF_ICE_SPELL_ID )
      return;

    dbc_proc_callback_t::trigger( source_data, target, state, type );
  }

  void execute( const spell_data_t*, player_t*, action_state_t* ) override
  {
    player->resource_gain( RESOURCE_RUNIC_POWER, BONUS_RUNIC_POWER, gain );
  }
};
}  // namespace chains_of_ice_runic_power

void item::chains_of_ice_runic_power( special_effect_t& effect )
{
  effect.name_str = "chains_of_ice_runic_power";
  effect.proc_chance_ = 1.0;
  new chains_of_ice_runic_power::callback_t( effect );
}

void item::heartpierce( special_effect_t& effect )
{
  struct invigorate_proc_t : public spell_t
  {
    // Display only: in game Invigoration is a buff on the player, so the report lists it with its uptime. The energy
    // still comes from this spell's ticks; the buff has no ticks or effects of its own.
    buff_t* shown;

    invigorate_proc_t( player_t* player, const spell_data_t* d ) :
      spell_t( "invigoration", player, d ), shown( nullptr )
    {
      may_miss = may_crit = harmful = may_dodge = may_parry = callbacks = false;
      tick_may_crit = hasted_ticks = false;
      dual = quiet = background = true;
      target = player;
      shown = make_buff( player, "invigoration_aura", d )
                ->set_name_reporting( "Invigoration" )
                ->set_chance( 1.0 )
                ->set_proc_callbacks( false )
                ->set_max_stack( 1 )
                ->set_period( timespan_t::zero() )
                ->set_tick_behavior( buff_tick_behavior::NONE )
                ->set_refresh_behavior( buff_refresh_behavior::DURATION );
    }

    void execute() override
    {
      spell_t::execute();
      shown->execute();  // not trigger(): its aura delay draws from the RNG and would shift every later roll
    }
  };

  // Heartpierce is one PPM from attacks made with either equipped weapon. The
  // generic modern callback also receives weaponless melee child actions; if
  // those are allowed through, Outlaw rolls the PPM once for virtually every
  // damage event and can keep Invigoration permanently refreshed.
  struct heartpierce_callback_t final : public dbc_proc_callback_t
  {
    heartpierce_callback_t( const special_effect_t& e )
      : dbc_proc_callback_t( e.item, e )
    {}

    void trigger( const proc_data_t& source_data, player_t* target, action_state_t* state,
                  proc_trigger_type_e type ) override
    {
      if ( !state || !state->action || !state->action->weapon )
        return;

      dbc_proc_callback_t::trigger( source_data, target, state, type );
    }
  };

  // The heroic dagger has a 12-second Invigoration spell; normal lasts 10.
  // The old implementation always selected the normal spell even for heroic.
  const bool heroic = effect.spell_id == 71892;  // 71892 is no longer registered (see register_special_effect below)
  unsigned spell_id = 0;
  switch ( effect.item -> player -> primary_resource() )
  {
    case RESOURCE_MANA:
      spell_id = heroic ? 71888 : 71881;
      break;
    case RESOURCE_ENERGY:
      spell_id = heroic ? 71887 : 71882;
      break;
    case RESOURCE_RAGE:
      spell_id = heroic ? 71886 : 71883;
      break;
    default:
      break;
  }

  if ( spell_id == 0 )
  {
    effect.type = SPECIAL_EFFECT_NONE;
    return;
  }

  /*
   * 12 Oct 2026, the Assassination dummy log above (Heartpierce off hand): 56 Invigorations (9 applied, 47 refreshed)
   * from 914 landed weapon hits and 472 Deadly Poison hits. Weapon hits that also landed a poison procced it 2.14x as
   * often as clean hits (8.51% vs 3.97%), so each poison hit is a roll of its own: 56 / 1,386 = 4.04% a roll. The sim
   * gave ~35 at 1 PPM. The item's trigger spell is Blessing of Light (Strength - the tank weapon's proc); the log has
   * no Blessing of Light on the rogue, so no buff is made from it: Invigoration is the whole effect.
   */
  effect.ppm_ = 0;
  effect.proc_chance_ = 0.0404;
  effect.disable_buff();
  effect.execute_action = new invigorate_proc_t( effect.item -> player, effect.item -> player -> find_spell( spell_id ) );

  new heartpierce_callback_t( effect );

  player_t* p = effect.item -> player;
  action_t* invigorate = effect.execute_action;
  const double chance = effect.proc_chance_;
  p -> bracketsim.poison_hit_listeners.push_back( [ p, invigorate, chance ]( player_t*, const weapon_t* ) {
    if ( p -> rng().roll( chance ) )
      invigorate -> execute();
  } );
}

struct felmouth_frenzy_driver_t : public spell_t
{
  struct felmouth_frenzy_damage_t : public spell_t
  {
    player_t* p;

    felmouth_frenzy_damage_t( const special_effect_t& effect ) :
      spell_t( "felmouth_frenzy_damage", effect.player, effect.player -> find_spell( 188505 ) ),
      p( effect.player )
    {
      background = true;
      callbacks = false;

      base_dd_max = base_dd_min = 0;
      spell_power_mod.direct = attack_power_mod.direct = 0.424;
    }

    double attack_direct_power_coefficient( const action_state_t* s ) const override
    {
      if ( s -> composite_spell_power() > s -> composite_attack_power() )
        return 0;

      return spell_t::attack_direct_power_coefficient( s );
    }

    double spell_direct_power_coefficient( const action_state_t* s ) const override
    {
      if ( s -> composite_spell_power() <= s -> composite_attack_power() )
        return 0;

      return spell_t::spell_direct_power_coefficient( s );
    }
  };

  size_t bolt_avg, bolt_magnitude;
  player_t* p;
  std::vector<unsigned> n_ticks;

  felmouth_frenzy_driver_t( const special_effect_t& effect ) :
    spell_t( "felmouth_frenzy", effect.player, effect.player -> find_spell( 188512 ) ),
    bolt_avg( as<int>( effect.player -> find_spell( 188534 ) -> effectN( 1 ).trigger() -> effectN( 1 ).base_value() ) ),
    bolt_magnitude( as<int>(bolt_avg * effect.player -> find_spell( 188534 ) -> effectN( 1 ).trigger() -> effectN( 1 ).m_delta() / 2.0) ),
    p( effect.player )
  {
    background = true;
    may_crit = callbacks = hasted_ticks = false;
    dynamic_tick_action = TICK_ACTION_NONE;
    // Estimated from logs
    base_tick_time = timespan_t::from_millis( 250 );
    dot_behavior = DOT_EXTEND;
    travel_speed = 0;

    tick_action = effect.player -> find_action( "felmouth_frenzy_damage" );
    if ( ! tick_action )
    {
      tick_action = effect.player -> create_proc_action( "felmouth_frenzy_damage", effect );
    }

    if ( ! tick_action )
    {
      tick_action = new felmouth_frenzy_damage_t( effect );
    }

    int min_ticks = as<int>( std::floor( bolt_avg - bolt_magnitude ) );
    int max_ticks = as<int>( std::ceil( bolt_avg + bolt_magnitude ) );
    int tick_steps = max_ticks - min_ticks + 1;
    for ( int i = 0; i < tick_steps; ++i )
    {
      n_ticks.push_back( min_ticks + i );
    }
  }

  void init_finished() override
  {
    spell_t::init_finished();

    // Can't be done on init() for abilities with tick_action() as the parent init() is called
    // before action_t::consolidate_snapshot_flags().
    snapshot_flags = STATE_AP | STATE_SP | STATE_TGT_MUL_TA;
    update_flags = STATE_TGT_MUL_TA;
  }

  timespan_t composite_dot_duration( const action_state_t* ) const override
  {
    size_t ticks = rng().range( n_ticks );
    assert( ticks >= 4 && ticks <= 6 );
    return base_tick_time * ticks;
  }

  double composite_total_spell_power() const override
  {
    // Fel Lash uses the player's highest primary school spellpower.
    double csp = 0.0;

    for ( school_e i = SCHOOL_NONE; i < SCHOOL_MAX_PRIMARY; i++ )
      csp = std::max( csp, p->composite_total_spell_power( i ) );

    return csp;
  }
};

void item::felmouth_frenzy( special_effect_t& effect )
{
  action_t* a = effect.player -> find_action( "felmouth_frenzy_driver" );
  if ( ! a )
  {
    a = effect.player -> create_proc_action( "felmouth_frenzy_driver", effect );
  }

  if ( ! a )
  {
    a = new felmouth_frenzy_driver_t( effect );
  }

  effect.execute_action = a;

  dbc_proc_callback_t* cb = new dbc_proc_callback_t( effect.player, effect );
  cb -> initialize();
}

// Matrix Restabilizer
// 96976 Driver
// 96977 Haste buff
// 96978 Critical Strike buff
// 96979 Mastery buff
void item::matrix_restabilizer( special_effect_t& effect )
{
  auto buffs    = std::make_shared<std::map<stat_e, buff_t*>>();
  (*buffs)[STAT_HASTE_RATING] = create_buff<stat_buff_t>( effect.player, "matrix_restabilized_haste_rating",
                                                              effect.player->find_spell( 96977 ), effect.item );
  (*buffs)[STAT_CRIT_RATING] = create_buff<stat_buff_t>( effect.player, "matrix_restabilized_crit_rating",
                                                              effect.player->find_spell( 96978 ), effect.item );
  (*buffs)[STAT_MASTERY_RATING] = create_buff<stat_buff_t>( effect.player, "matrix_restabilized_mastery_rating",
                                                              effect.player->find_spell( 96979 ), effect.item );

  struct matrix_restabilizer_cb_t : public dbc_proc_callback_t
  {
    std::shared_ptr<std::map<stat_e, buff_t*>> buffs;

    matrix_restabilizer_cb_t( const special_effect_t& effect, std::shared_ptr<std::map<stat_e, buff_t*>> b )
      : dbc_proc_callback_t( effect.item, effect ), buffs( std::move( b ) )
    {
    }

    void execute( const spell_data_t*, player_t*, action_state_t* ) override
    {
      static constexpr std::array<stat_e, 3> ratings = { STAT_MASTERY_RATING, STAT_HASTE_RATING,
                                                         STAT_CRIT_RATING };

      stat_e max_stat = util::highest_stat( listener, ratings );

      (*buffs)[max_stat]->trigger();
    }
  };

  new matrix_restabilizer_cb_t( effect, buffs );
}

struct empty_drinking_horn_damage_t : public melee_attack_t
{
  empty_drinking_horn_damage_t( const special_effect_t& effect ) :
    melee_attack_t( "fel_burn", effect.player, effect.player -> find_spell( 184256 ) )
  {
    background = special = tick_may_crit = true;
    may_crit = callbacks = false;
    base_td = data().effectN( 1 ).average( effect.item );
    weapon_multiplier = 0;
    item = effect.item;
    dot_behavior = dot_behavior_e::DOT_NONE;
  }
};

struct empty_drinking_horn_cb_t : public dbc_proc_callback_t
{
  action_t* burn;
  empty_drinking_horn_cb_t( const special_effect_t& effect ):
    dbc_proc_callback_t( effect.player, effect )
  {
    burn = effect.player -> find_action( "fel_burn" );
    if ( !burn )
    {
      burn = effect.item -> player -> create_proc_action( "fel_burn", effect );
    }

    if ( !burn )
    {
      burn = new empty_drinking_horn_damage_t( effect );
    }
  }

  void execute( const spell_data_t*, player_t* t, action_state_t* ) override
  {
    burn->execute_on_target( t );
  }
};

void item::empty_drinking_horn( special_effect_t& effect )
{
  effect.proc_flags2_ = PF2_ALL_HIT;

  new empty_drinking_horn_cb_t( effect );
}

void item::discordant_chorus( special_effect_t& effect )
{
  struct fel_cleave_t: public melee_attack_t
  {
    fel_cleave_t( const special_effect_t& effect ):
      melee_attack_t( "fel_cleave", effect.player, effect.driver() -> effectN( 1 ).trigger() )
    {
      background = special = may_crit = true;
      callbacks = false;
      base_dd_min = base_dd_max = data().effectN( 1 ).average( effect.item );
      weapon_multiplier = 0;
      aoe = -1;
      item = effect.item;
    }
  };

  action_t* action = effect.player -> find_action( "fel_cleave" );

  if ( !action )
  {
    action = effect.player -> create_proc_action( "fel_cleave", effect );
  }

  if ( !action )
  {
    action = new fel_cleave_t( effect );
  }

  effect.execute_action = action;
  effect.proc_flags2_ = PF2_ALL_HIT;

  new dbc_proc_callback_t( effect.player, effect );
}

struct hammering_blows_buff_t : public stat_buff_t
{
  struct enable_event_t : public event_t
  {
    dbc_proc_callback_t* driver;

    enable_event_t( dbc_proc_callback_t* cb )
      : event_t( *cb->listener, timespan_t::zero() ), driver( cb )
    {
    }

    const char* name() const override
    { return "hammering_blows_enable_event"; }

    void execute() override
    {
      driver -> activate();
    }
  };

  dbc_proc_callback_t* stack_driver;

  hammering_blows_buff_t( const special_effect_t& source_effect ) :
    stat_buff_t( source_effect.player, "hammering_blows",
                 source_effect.trigger(), source_effect.item ),
    stack_driver( nullptr )
  {
    set_refresh_behavior( buff_refresh_behavior::DISABLED );
  }

  void execute( int stacks, double value, timespan_t duration ) override
  {
    bool state_change = current_stack == 0;
    stat_buff_t::execute( stacks, value, duration );

    if ( state_change )
    {
      make_event<enable_event_t>( *sim, stack_driver );
    }
  }

  void expire_override( int expiration_stacks, timespan_t remaining_duration ) override
  {
    stat_buff_t::expire_override( expiration_stacks, remaining_duration );

    stack_driver -> deactivate();
  }

  void reset() override
  {
    stat_buff_t::reset();

    stack_driver -> deactivate();
  }
};

struct hammering_blows_driver_cb_t : public dbc_proc_callback_t
{
  hammering_blows_driver_cb_t( const special_effect_t& effect ) :
    dbc_proc_callback_t( effect.player, effect )
  { }

  void execute( const spell_data_t*, player_t*, action_state_t* ) override
  {
    int stack = proc_buff -> check();

    if ( stack == 0 )
    {
      proc_buff -> trigger();
    }
    // Kludge refresh, since the buff is refresh-disabled and we have no way of bumping stacks
    // without refreshing the whole buff.
    else
    {
      proc_buff -> refresh_behavior = buff_refresh_behavior::DURATION;
      proc_buff -> refresh( 0, buff_t::DEFAULT_VALUE(), proc_buff -> data().duration() );
      proc_buff -> refresh_behavior = buff_refresh_behavior::DISABLED;
    }
  }
};

// Secondary initialization for the stack-gain driver for insatiable hunger
void insatiable_hunger_2( special_effect_t& effect )
{
  effect.proc_chance_ = 1.0;
  effect.custom_buff = buff_t::find( effect.player, "hammering_blows" );

  hammering_blows_buff_t* b = static_cast<hammering_blows_buff_t*>( effect.custom_buff );

  b -> stack_driver = new dbc_proc_callback_t( effect.player, effect );
}

void item::insatiable_hunger( special_effect_t& effect )
{
  // Setup a secondary driver when the buff is up to generate stacks to it
  special_effect_t* effect_driver = new special_effect_t( effect.player );
  effect_driver -> type = SPECIAL_EFFECT_EQUIP;
  effect_driver -> name_str = "hammering_blows_driver";
  effect_driver -> spell_id = effect.trigger() -> id();
  effect_driver -> custom_init = insatiable_hunger_2;

  // And make it a player-special effect for now
  effect.player -> special_effects.push_back( effect_driver );

  // Instatiate the actual buff
  effect.custom_buff = new hammering_blows_buff_t( effect );

  new hammering_blows_driver_cb_t( effect );
}

// Int DPS 4 trinket aoe effect, emits from the Mark of Doomed target
struct doom_nova_t : public spell_t
{
  doom_nova_t( const special_effect_t& effect ) :
    spell_t( "doom_nova", effect.player, effect.player -> find_spell( 184075 ) )
  {
    background = may_crit = true;
    callbacks = false;

    base_dd_min = base_dd_max = data().effectN( 1 ).average( effect.item );
    item = effect.item;

    aoe = -1;
  }
};

// Callback driver that executes the Doom Nova on the enemy when the Mark of Doom
// debuff is up.
struct mark_of_doom_damage_driver_t : public dbc_proc_callback_t
{
  action_t* damage;
  player_t* target;

  mark_of_doom_damage_driver_t( const special_effect_t& effect, action_t* d, player_t* t ) :
    dbc_proc_callback_t( effect.player, effect ), damage( d ), target( t )
  { }

  void trigger( const proc_data_t& data, player_t* t, action_state_t* s, proc_trigger_type_e type ) override
  {
    if ( t != target )
    {
      return;
    }

    dbc_proc_callback_t::trigger( data, t, s, type );
  }

  void execute( const spell_data_t*, player_t* t, action_state_t* ) override
  {
    damage -> target = t;
    damage -> execute();
  }
};

// Specialized Mark of Doom debuff, enables/disables mark_of_doom_driver_t (above) when the debuff
// goes up/down.
struct mark_of_doom_t : public buff_t
{
  mark_of_doom_damage_driver_t* driver_cb;
  action_t* damage_spell;
  special_effect_t* effect;

  mark_of_doom_t( const actor_pair_t& p, const special_effect_t* e, const spell_data_t* s, action_t* a )
    : buff_t( p, "mark_of_doom", s, e ? e->item : nullptr ), damage_spell( a )
  {
    set_activated( false );

    // Special effect to drive the AOE damage callback
    effect = new special_effect_t( p.source );
    effect -> name_str = "mark_of_doom_damage_driver";
    effect -> proc_chance_ = 1.0;
    effect -> proc_flags_ = PF_MAGIC_SPELL | PF_NONE_HARMFUL;
    effect -> proc_flags2_ = PF2_ALL_HIT;
    p.source -> special_effects.push_back( effect );

    // And create, initialized and deactivate the callback
    driver_cb = new mark_of_doom_damage_driver_t( *effect, damage_spell, p.target );
    driver_cb -> initialize();
  }

  void expire_override( int expiration_stacks, timespan_t remaining_duration ) override
  {
    buff_t::expire_override( expiration_stacks, remaining_duration );

    driver_cb -> deactivate();
  }

  void execute( int stacks, double value, timespan_t duration ) override
  {
    buff_t::execute( stacks, value, duration );

    driver_cb -> activate();
  }

  void reset() override
  {
    buff_t::reset();

    driver_cb -> deactivate();
  }
};

// Prophecy of Fear base driver, handles the proccing (triggering) of Mark of Doom on targets
struct prophecy_of_fear_driver_t : public dbc_proc_callback_t
{
  action_t* damage;
  const special_effect_t* eff;

  prophecy_of_fear_driver_t( const special_effect_t& effect ) :
    dbc_proc_callback_t( effect.player, effect ), eff( &effect )
  {
    damage = new doom_nova_t( effect );
  }

  buff_t* create_debuff( player_t* t ) override
  {
    return new mark_of_doom_t( { t, listener }, eff, eff->trigger(), damage );
  }

  void execute( const spell_data_t*, player_t* t, action_state_t* ) override
  {
    get_debuff( t )->trigger();
  }
};

void item::prophecy_of_fear( special_effect_t& effect )
{
  effect.proc_flags_ = effect.driver() -> proc_flags() | PF_NONE_HARMFUL;
  effect.proc_flags2_ = PF2_ALL_HIT;

  new prophecy_of_fear_driver_t( effect );
}

struct darklight_ray_t : public spell_t
{
  darklight_ray_t( const special_effect_t& effect ) :
    spell_t( "darklight_ray", effect.player, effect.player -> find_spell( 183950 ) )
  {
    background = may_crit = true;
    callbacks = false;
    item = effect.item;

    base_dd_min = base_dd_max = effect.driver() -> effectN( 1 ).average( effect.item );

    aoe = -1;
  }
};

void item::unblinking_gaze_of_sethe( special_effect_t& effect )
{
  action_t* action = effect.player -> find_action( "darklight_ray" );
  if ( ! action )
  {
    action = effect.player -> create_proc_action( "darklight_ray", effect );
  }

  if ( ! action )
  {
    action = new darklight_ray_t( effect );
  }

  effect.execute_action = action;
  effect.proc_flags2_= PF2_ALL_HIT;

  new dbc_proc_callback_t( effect.player, effect );
}

struct soul_capacitor_explosion_t : public spell_t
{
  double explosion_multiplier;

  soul_capacitor_explosion_t( player_t* player, special_effect_t& effect ) :
    spell_t( "spirit_eruption", player, player -> find_spell( 184559 ) ),
    explosion_multiplier( 0 )
  {
    background = split_aoe_damage = true;
    callbacks = false;
    aoe = -1;
    item = effect.item;

    explosion_multiplier = 1.0 + player -> find_spell( effect.spell_id ) -> effectN( 1 ).average( effect.item ) / 10000.0;
  }

  void init() override
  {
    spell_t::init();

    snapshot_flags = STATE_MUL_SPELL_DA | STATE_MUL_PLAYER_DAM;
    update_flags = 0;
  }

  double composite_da_multiplier( const action_state_t* ) const override
  { return explosion_multiplier; }
};


struct soul_capacitor_buff_t;

struct spirit_shift_explode_callback_t
{
  soul_capacitor_buff_t* buff;

  spirit_shift_explode_callback_t( soul_capacitor_buff_t* b );
  void operator()(player_t*);
};


struct soul_capacitor_buff_t : public buff_t
{
  // Explosion here
  spell_t* explosion;

  soul_capacitor_buff_t( player_t* player, special_effect_t& effect ) :
    buff_t( player, "spirit_shift", player -> find_spell( 184293 ), effect.item ),
    explosion( new soul_capacitor_explosion_t( player, effect ) )
  { }

  void expire_override( int expiration_stacks, timespan_t remaining_duration ) override
  {
    buff_t::expire_override( expiration_stacks, remaining_duration );

    if ( current_value > 0 && ! player -> is_sleeping() )
    {
      explosion -> base_dd_min = explosion -> base_dd_max = current_value;
      explosion -> execute();
    }
  }
};

spirit_shift_explode_callback_t::spirit_shift_explode_callback_t( soul_capacitor_buff_t* b ) :
  buff( b )
{ }

void spirit_shift_explode_callback_t::operator()(player_t* player)
{
  if ( player != player -> sim -> target )
  {
    return;
  }

  buff -> expire();
}

void item::soul_capacitor( special_effect_t& effect )
{
  auto b = new soul_capacitor_buff_t( effect.player, effect );

  effect.custom_buff = b;
  // Perform Spirit Shift accounting just before the target actor is damaged. Spirit Shift will stop
  // the assessing of the state object.
  effect.player -> assessor_out_damage.add( assessor::TARGET_DAMAGE - 1, [ b ]( result_amount_type, action_state_t* state ) {
    player_t* p = state -> action -> player;
    if ( ! b -> up() || ! state -> target -> is_enemy() )
    {
      return assessor::CONTINUE;
    }

    if ( p -> sim -> debug )
    {
      p -> sim -> out_debug.printf( "%s spirit_shift accumulates %.0f damage.",
        p -> name(), state -> result_amount );
    }

    b -> current_value += state -> result_amount;
    // All damage is absorbed, so make the result be zero
    state -> result_amount = 0;

    return assessor::STOP;
  } );

  effect.activation_cb = [ b ]() {
    b->sim->target_non_sleeping_list.register_callback( spirit_shift_explode_callback_t( b ) );
  };

  new dbc_proc_callback_t( effect.player, effect );
}


const char* BLADEMASTER_PET_NAME = "mirror_image_(trinket)";

struct felstorm_tick_t : public melee_attack_t
{
  felstorm_tick_t( pet_t* p ) :
    melee_attack_t( "felstorm_tick", p, p -> find_spell( 184280 ) )
  {
    school = SCHOOL_PHYSICAL;

    background = special = may_crit = true;
    callbacks = false;
    aoe = -1;
    range = data().effectN( 1 ).radius();

    weapon = &( p -> main_hand_weapon );
  }

  void init_finished() override
  {
    // Find first blademaster pet, it'll be the first trinket-created pet
    pet_t* main_pet = player -> cast_pet() -> owner -> find_pet( BLADEMASTER_PET_NAME );
    if ( player != main_pet )
    {
      stats = main_pet -> find_action( "felstorm_tick" ) -> stats;
    }

    melee_attack_t::init_finished();
  }
};

struct felstorm_t : public melee_attack_t
{
  felstorm_t( pet_t* p, const util::string_view opts ) :
    melee_attack_t( "felstorm", p, p -> find_spell( 184279 ) )
  {
    parse_options( opts );

    callbacks = may_miss = may_block = may_parry = false;
    hasted_ticks = true;
    trigger_gcd = timespan_t::from_seconds( 1.0 );

    tick_action = new felstorm_tick_t( p );
  }

  // Make dot long enough to last for the duration of the summon
  timespan_t composite_dot_duration( const action_state_t* ) const override
  { return sim -> expected_iteration_time; }

  void init_finished() override
  {
    pet_t* main_pet = player -> cast_pet() -> owner -> find_pet( BLADEMASTER_PET_NAME );
    if ( player != main_pet )
    {
      stats = main_pet -> find_action( "felstorm" ) -> stats;
    }

    melee_attack_t::init_finished();
  }
};

struct blademaster_pet_t : public pet_t
{
  action_t* felstorm;

  blademaster_pet_t( player_t* owner ) :
    pet_t( owner -> sim, owner, BLADEMASTER_PET_NAME, true, true ),
    felstorm( nullptr )
  {
    main_hand_weapon.type = WEAPON_BEAST;
    // Verified 5/11/15, TODO: Check if this is still the same on live
    owner_coeff.ap_from_ap = 1.0;

    // Magical constants for base damage
    double damage_range = 0.4;
    double base_dps = owner -> dbc->spell_scaling( PLAYER_SPECIAL_SCALE, owner -> level() ) * 4.725;
    double min_dps = base_dps * ( 1 - damage_range / 2.0 );
    double max_dps = base_dps * ( 1 + damage_range / 2.0 );
    main_hand_weapon.swing_time = timespan_t::from_seconds( 2.0 );
    main_hand_weapon.min_dmg =  min_dps * main_hand_weapon.swing_time.total_seconds();
    main_hand_weapon.max_dmg =  max_dps * main_hand_weapon.swing_time.total_seconds();
  }

  timespan_t available() const override
  { return timespan_t::from_seconds( 20.0 ); }

  void init_action_list() override
  {
    action_list_str = "felstorm,if=!ticking";

    pet_t::init_action_list();
  }

  void dismiss( bool expired = false ) override
  {
    pet_t::dismiss( expired );

    if ( dot_t* d = felstorm -> find_dot( felstorm -> target ) )
    {
      d -> cancel();
    }
  }

  action_t* create_action( util::string_view name,
                           util::string_view options_str ) override
  {
    if ( name == "felstorm" )
    {
      felstorm = new felstorm_t( this, options_str );
      return felstorm;
    }

    return pet_t::create_action( name, options_str );
  }
};

struct burning_mirror_t : public spell_t
{
  size_t n_mirrors;
  std::vector<pet_t*> pets;
  const spell_data_t* summon_spell;

  burning_mirror_t( const special_effect_t& effect ) :
    spell_t( "burning_mirror", effect.player, effect.driver() ),
    n_mirrors( static_cast<size_t>( effect.driver() -> effectN( 1 ).base_value() ) ),
    summon_spell( effect.player -> find_spell( 184271 ) )
  {
    background = true;
    may_miss = may_crit = callbacks = harmful = false;

    if ( effect.player -> specialization() == HUNTER_BEAST_MASTERY )
    {
      n_mirrors /= 2;
    }

    bool use_custom = true;
    for ( size_t i = 0; i < n_mirrors; ++i )
    {
      pet_t* blade_master = nullptr;
      if ( use_custom )
        blade_master = effect.player -> create_pet( BLADEMASTER_PET_NAME );
      if ( blade_master == nullptr )
      {
        use_custom = false;
        blade_master = new blademaster_pet_t( effect.player );
      }
      pets.push_back( blade_master );

      // Spawn every other image in front of the target
      if ( i % 2 )
        pets[ i ] -> base.position = POSITION_FRONT;
    }
  }

  void execute() override
  {
    spell_t::execute();

    for ( size_t i = 0; i < n_mirrors; ++i )
    {
      pets[ i ] -> summon( summon_spell -> duration() );
    }
  }
};

void item::mirror_of_the_blademaster( special_effect_t& effect )
{
  // Disabled because pet data is severely out of date.
  effect.type = SPECIAL_EFFECT_NONE;
  return;

  action_t* action = effect.player -> find_action( "burning_mirror" );
  if ( ! action )
  {
    action = effect.player -> create_proc_action( "burning_mirror", effect );
  }

  if ( ! action )
  {
    action = new burning_mirror_t( effect );
  }

  effect.execute_action = action;
  // Changing the special effect type to _USE (from _CUSTOM) is necessary so use_item_t action can
  // properly detect the special effect.
  effect.type = SPECIAL_EFFECT_USE;
}

void item::tyrants_decree( special_effect_t& effect )
{
  struct tyrants_decree_callback_t : public dbc_proc_callback_t
  {
    double cancel_threshold;
    buff_t* tyrant;

    tyrants_decree_callback_t( player_t* player, const special_effect_t& effect, buff_t* b ) :
      dbc_proc_callback_t( player, effect ), tyrant( b )
    {
      cancel_threshold = effect.driver() -> effectN( 2 ).percent();
    }

    void trigger( const proc_data_t&, player_t*, action_state_t*, proc_trigger_type_e ) override
    {
      if ( listener->resources.pct( RESOURCE_HEALTH ) < cancel_threshold )
        tyrant->expire();
    }
  };

  auto trigger =
      make_buff<stat_buff_t>( effect.player, "tyrants_immortality", effect.player->find_spell( 184770 ) )
          ->add_stat( STAT_STAMINA, effect.player->find_spell( 184770 )->effectN( 1 ).average( effect.item ) )
          ->set_duration( timespan_t::zero() );  // indefinite, this will never expire naturally so might as well save
                                                 // some CPU cycles

  auto driver = make_buff( effect.player, "tyrants_decree_driver", effect.driver() )
    ->set_period( effect.driver()->effectN( 1 ).period() )
    ->set_tick_behavior( buff_tick_behavior::REFRESH )
    ->set_quiet( true )
    ->set_tick_callback( [ trigger ]( buff_t* b, int, timespan_t ) {
      if ( b->player->resources.pct( RESOURCE_HEALTH ) > b->data().effectN( 2 ).percent() )
        trigger->trigger();
    } );

  // Assume actor has stacked the buff to max stack precombat.
  effect.player->register_on_arise_callback( effect.player, [ driver, trigger ]() {
    driver->trigger();
    trigger->trigger( trigger->max_stack() );
  } );

  // Create a callback that triggers on damage taken to check if the buff should be expired.
  effect.proc_flags_= PF_ALL_DAMAGE_TAKEN;
  effect.proc_chance_ = 1.0;

  new tyrants_decree_callback_t( effect.player, effect, trigger );
}

void item::warlords_unseeing_eye( special_effect_t& effect )
{
  // Store the magic mitigation number in a player-scope variable.
  auto magic = effect.driver()->effectN( 2 ).average( effect.item ) / 10000.0;
  // Register our handler function so it can be managed by player_t::account_absorb_buffs()
  effect.player->instant_absorb_list.insert( std::make_pair(
      effect.spell_id,
      instant_absorb_t( effect.player, effect.driver(), "warlords_unseeing_eye", [ magic ]( const action_state_t* s ) {
        /* Absorb is based on what the player's HP would be after taking the damage,
          accounting for absorbs that occur prior but ignoring the rest.

          Max current health to 0 to keep the trinket's value somewhat sane when the
          actor goes negative.

          TOCHECK: If the actor would die from the hit, does the size of the absorb
          scale with the amount of overkill? */
        player_t* p = s->target;

        double absorb_amount = s->result_amount * magic;

        absorb_amount *= 1 - ( std::max( p->resources.current[ RESOURCE_HEALTH ], 0.0 ) - s->result_amount ) /
                                 p->resources.max[ RESOURCE_HEALTH ];

        return absorb_amount;
      } ) ) );

  // Push the effect into the priority list.
  effect.player -> absorb_priority.push_back( 184762 );
}

// Normally this would be parsed automatically, however since we already use soul_fragment for
// other buffs we need to specifically define this so they don't trigger each other
void item::necromantic_focus( special_effect_t& effect )
{
  auto buff = buff_t::find( effect.player, "soul_fragment_trinket" );
  if ( !buff )
  {
    buff = make_buff<stat_buff_t>( effect.player, "soul_fragment_trinket", effect.trigger() )
               ->add_stat( STAT_MASTERY_RATING, effect.trigger()->effectN( 1 ).average( effect.item ) );
  }

  effect.proc_flags_  = PF_PERIODIC;
  effect.proc_flags2_ = PF2_ALL_HIT | PF2_PERIODIC_DAMAGE;
  effect.custom_buff  = buff;

  new dbc_proc_callback_t( effect.player, effect );
}

void item::sorrowsong( special_effect_t& effect )
{
  new dbc_proc_callback_t( effect.player, effect );

  effect.player->callbacks.register_callback_trigger_function(
      effect.spell_id, dbc_proc_callback_t::trigger_fn_type::CONDITION,
      [ effect ]( auto, const auto&, player_t* t, auto, auto ) {
        return t->health_percentage() <= effect.driver()->effectN( 1 ).base_value();
      } );
}

struct touch_of_the_grave_t : public spell_t
{
  touch_of_the_grave_t( player_t* p, const spell_data_t* spell ) :
    spell_t( "touch_of_the_grave", p, spell )
  {
    background = may_crit = true;
    base_dd_min = base_dd_max = 0;
    ap_type = attack_power_type::NO_WEAPON;
    // these are sadly hardcoded in the tooltip
    attack_power_mod.direct = 1.25 * .25;
    spell_power_mod.direct = 1.0 * .25;
  }

  double attack_direct_power_coefficient( const action_state_t* s ) const override
  {
    const double ap = attack_power_mod.direct * s -> composite_attack_power();
    const double sp = spell_power_mod.direct * s -> composite_spell_power();

    if ( ap <= sp )
      return 0;
    return spell_t::attack_direct_power_coefficient( s );
  }

  double spell_direct_power_coefficient( const action_state_t* s ) const override
  {
    const double ap = attack_power_mod.direct * s -> composite_attack_power();
    const double sp = spell_power_mod.direct * s -> composite_spell_power();

    if ( ap > sp )
      return 0;
    return spell_t::spell_direct_power_coefficient( s );
  }
};

void racial::touch_of_the_grave( special_effect_t& effect )
{
  effect.execute_action = new touch_of_the_grave_t( effect.player, effect.trigger() );

  new dbc_proc_callback_t( effect.player, effect );
}

void racial::entropic_embrace( special_effect_t& effect )
{
  buff_t* base_buff = buff_t::find( effect.player, "entropic_embrace" );
  if ( base_buff == nullptr )
  {
    base_buff = make_buff( effect.player, "entropic_embrace", effect.trigger() )
      ->add_invalidate( CACHE_PLAYER_DAMAGE_MULTIPLIER )
      ->add_invalidate( CACHE_PLAYER_HEAL_MULTIPLIER );
    effect.player->buffs.entropic_embrace = base_buff;
  }

  effect.custom_buff = base_buff;
  new dbc_proc_callback_t( effect.player, effect );
}

void racial::brush_it_off( special_effect_t& effect )
{
  struct brush_it_off_cb_t : public dbc_proc_callback_t
  {
    action_t* regen;
    double heal_pct;

    brush_it_off_cb_t( const special_effect_t& e )
      : dbc_proc_callback_t( e.player, e ), heal_pct( e.driver()->effectN( 2 ).percent() )
    {
      regen = new residual_action::residual_periodic_action_t<proc_heal_t>( "brush_it_off", e.player,
                                                                            e.player->find_spell( 291843 ) );
    }

    void execute( const spell_data_t*, player_t*, action_state_t* s ) override
    {
      residual_action::trigger( regen, listener, s->result_amount * heal_pct );
    }
  };

  new brush_it_off_cb_t( effect );
}

struct embrace_of_bwonsamdi_t : public spell_t
{
  embrace_of_bwonsamdi_t(player_t* p, const spell_data_t* sd) :
    spell_t("embrace_of_bwonsamdi", p, sd)
  {
    background = true;
    ap_type = attack_power_type::NO_WEAPON; //TOCHECK: Is this true? Based off of Touch of the Grave right now.
    base_dd_min = base_dd_max = 0;
    //Hardcoded tooltip values
    attack_power_mod.direct = 0.22;
    spell_power_mod.direct = 0.22;
  }

  double attack_direct_power_coefficient( const action_state_t* s ) const override
  {
    const double ap = attack_power_mod.direct * s -> composite_attack_power();
    const double sp = spell_power_mod.direct * s -> composite_spell_power();

    if ( ap <= sp )
      return 0;
    return spell_t::attack_direct_power_coefficient( s );
  }

  double spell_direct_power_coefficient( const action_state_t* s ) const override
  {
    const double ap = attack_power_mod.direct * s -> composite_attack_power();
    const double sp = spell_power_mod.direct * s -> composite_spell_power();

    if ( ap > sp )
      return 0;
    return spell_t::spell_direct_power_coefficient( s );
  }
};

struct embrace_of_kimbul_t : public spell_t
{
  embrace_of_kimbul_t(player_t* p, const spell_data_t* sd) :
    spell_t("embrace_of_kimbul", p, sd)
  {
    tick_may_crit = false; //TOCHECK: Longer test needed with max level character for these values
    background = true;
    hasted_ticks = false;
    dot_max_stack = sd->max_stacks();
    dot_behavior = DOT_REFRESH_DURATION;
    ap_type = attack_power_type::NO_WEAPON;
    attack_power_mod.tick = 0.075; //Hardcoded in tooltip
    spell_power_mod.tick = 0.075;
  }

  double attack_tick_power_coefficient( const action_state_t* s ) const override
  {
    const double ap = attack_power_mod.tick * s -> composite_attack_power();
    const double sp = spell_power_mod.tick * s -> composite_spell_power();

    if ( ap <= sp )
      return 0;
    return spell_t::attack_tick_power_coefficient( s );
  }

  double spell_tick_power_coefficient( const action_state_t* s ) const override
  {
    const double ap = attack_power_mod.tick * s -> composite_attack_power();
    const double sp = spell_power_mod.tick * s -> composite_spell_power();

    if ( ap > sp )
      return 0;
    return spell_t::spell_tick_power_coefficient( s );
  }
};

void racial::zandalari_loa( special_effect_t& effect )
{
  if ( create_fallback_buffs( effect, { "embrace_of_paku" } ) )
    return;

  if ( effect.player->zandalari_loa == player_t::AKUNDA )
  {
    // Akunda - Healing Proc (not implemented)
  }
  else if ( effect.player->zandalari_loa == player_t::GONK )
  {
    effect.player->base.stacking_movement_speed_modifier += effect.player->find_spell( 292362 )->effectN( 1 ).percent();
  }
  else if ( effect.player->zandalari_loa == player_t::BWONSAMDI )
  {
    // Bwonsamdi - 100% of damage done is returned as healing (healing not implemented)
    special_effect_t* driver = new special_effect_t( effect.player );
    driver->source = SPECIAL_EFFECT_SOURCE_RACE;
    unique_gear::initialize_special_effect( *driver, 292360 );
    driver->execute_action = new embrace_of_bwonsamdi_t( effect.player, effect.player->find_spell( 292380 ) );

    effect.player->special_effects.push_back( driver );

    new dbc_proc_callback_t( effect.player, *driver );
  }
  else if ( effect.player->zandalari_loa == player_t::KIMBUL )
  {
    // Kimbul - Chance to apply bleed dot, max stack of 3
    special_effect_t* driver = new special_effect_t( effect.player );
    driver->source = SPECIAL_EFFECT_SOURCE_RACE;
    unique_gear::initialize_special_effect( *driver, 292363 );
    driver->execute_action = new embrace_of_kimbul_t( effect.player, effect.player->find_spell( 292473 ) );

    effect.player->special_effects.push_back( driver );

    new dbc_proc_callback_t( effect.player, *driver );
  }
  else if ( effect.player->zandalari_loa == player_t::KRAGWA )
  {
    // Kragwa - Grants health and armor (not implemented)
  }
  else if ( effect.player->zandalari_loa == player_t::PAKU )
  {
    special_effect_t* driver = new special_effect_t( effect.player );
    driver->source = SPECIAL_EFFECT_SOURCE_RACE;
    unique_gear::initialize_special_effect( *driver, 292361 );  // Permanent buff spell id, contains proc data

    // Paku - Grants crit chance
    buff_t* paku = buff_t::find( effect.player, "embrace_of_paku" );
    if ( paku == nullptr )
    {
      // Buff spell data contains duration and amount
      paku = make_buff( effect.player, "embrace_of_paku", effect.player->find_spell( 292463 ) )
        ->set_pct_buff_type_from_data( true );
    }

    driver->custom_buff = paku;

    effect.player->special_effects.push_back( driver );

    new dbc_proc_callback_t( driver->player, *driver );
  }
}

void racial::combat_analysis( special_effect_t& effect )
{
  const spell_data_t* buff_spell = effect.player->find_spell( 312923 );
  effect.stat                    = effect.player->convert_hybrid_stat( STAT_STR_AGI_INT );

  buff_t* buff = buff_t::find( effect.player, "combat_analysis" );
  if ( !buff )
  {
    buff = make_buff<stat_buff_t>( effect.player, "combat_analysis", buff_spell )
               ->add_stat( effect.stat, buff_spell->effectN( 1 ).average( effect.player ) );
    buff->set_max_stack( as<int>( buff_spell->effectN( 3 ).base_value() ) );
  }

  effect.player->register_combat_begin( [buff, buff_spell]( player_t* ) {
    make_repeating_event( *buff->sim, buff_spell->effectN( 1 ).period(), [buff]() { buff->trigger(); } );
  } );
}

void generic::skyfury( special_effect_t& effect )
{
  struct skyfury_cb_t : public dbc_proc_callback_t
  {
    proc_t* proc_mh, *proc_oh;

    skyfury_cb_t( const special_effect_t& effect ) :
      dbc_proc_callback_t( effect.player, effect ), proc_mh( nullptr ), proc_oh( nullptr )
    {
      if ( effect.player->items[ SLOT_MAIN_HAND ].active() &&
           effect.player->items[ SLOT_MAIN_HAND ].dbc_inventory_type() != INVTYPE_RANGED )
      {
        proc_mh = effect.player->get_proc( "Skyfury (Main Hand)" );
      }

      if ( effect.player->items[ SLOT_OFF_HAND ].active() &&
           effect.player->items[ SLOT_OFF_HAND ].dbc_inventory_type() != INVTYPE_RANGED )
      {
        proc_oh = effect.player->get_proc( "Skyfury (Off Hand)" );
      }
    }

    void trigger( const proc_data_t& data, player_t* t, action_state_t* s, proc_trigger_type_e type ) override
    {
      if ( !s->action->weapon )
      {
        return;
      }

      auto action = s->action->weapon->slot == SLOT_MAIN_HAND
        ? s->action->player->main_hand_attack
        : s->action->player->off_hand_attack;

      // If for some reason there's no auto attack action that would initialize the attack, bail out
      if ( !action )
      {
        return;
      }

      dbc_proc_callback_t::trigger( data, t, s, type );
    }

    void execute( const spell_data_t*, player_t* t, action_state_t* state ) override
    {
      auto atk = state->action->weapon->slot == SLOT_MAIN_HAND
        ? state->action->player->main_hand_attack
        : state->action->player->off_hand_attack;
      auto proc = state->action->weapon->slot == SLOT_MAIN_HAND
        ? proc_mh
        : proc_oh;

      auto old_target = atk->target;

      listener->sim->print_log( "{} skyfury repeats {}", *listener, *atk );
      if ( proc )
      {
        proc->occur();
      }

      auto old_may_miss = atk->may_miss;

      atk->may_miss = false;
      atk->repeating = false;
      atk->set_target( t );
      atk->execute();

      atk->repeating = true;
      atk->may_miss = old_may_miss;
      atk->set_target( old_target );
    }
  };

  if ( effect.player->is_enemy() || effect.player->type == HEALING_ENEMY )
  {
    return;
  }

  new skyfury_cb_t( effect );
}

void generic::enable_all_item_effects( special_effect_t& effect )
{
  if ( !effect.player->sim->enable_all_item_effects )
  {
    effect.type = SPECIAL_EFFECT_NONE;
    return;
  }

  struct enable_all_item_effects_t : public action_t
  {
    std::vector<special_effect_t*> action_effects;
    std::vector<special_effect_t*> buff_effects;

    enable_all_item_effects_t( const special_effect_t& e )
      : action_t( action_e::ACTION_USE, "enable_all_item_effects", e.player )
    {
      callbacks = false;
      cooldown->duration = 20_s;
    }

    void init() override
    {
      action_t::init();

      for ( auto id : midnight::__mid_special_effect_ids )
      {
        if ( auto eff = find_special_effect( player, id, SPECIAL_EFFECT_USE ) )
        {
          if ( eff->custom_buff )
            buff_effects.push_back( eff );

          if ( eff->execute_action )
            action_effects.push_back( eff );
        }
      }
    }

    result_e calculate_result( action_state_t* ) const override
    {
      return result_e::RESULT_NONE;
    }

    void execute() override
    {
      action_t::execute();

      for ( auto eff : buff_effects )
        eff->custom_buff->trigger();

      for ( auto eff : action_effects )
        if ( eff->execute_action->action_ready() )
          eff->execute_action->execute();
    }
  };

  effect.execute_action = new enable_all_item_effects_t( effect );
}

bool stat_fits_criteria( stat_e stat, stat_e criteria )
{
  if ( !stat )
    return false;

  if ( criteria == STAT_ALL )
    return true;

  if ( criteria == STAT_ANY_DPS )
    return stat != STAT_LEECH_RATING && stat != STAT_SPEED_RATING && stat != STAT_AVOIDANCE_RATING;

  return stat == criteria;
}

// Figure out if a given generic buff (associated with a trinket/item) is a
// stat buff of the correct type
bool buff_has_stat( const buff_t* buff, stat_e stat )
{
  if ( ! buff )
    return false;

  // Not a stat buff
  const stat_buff_t* stat_buff = dynamic_cast< const stat_buff_t* >( buff );
  if ( ! stat_buff )
    return false;

  // At this point, if "any" was specificed, we're satisfied
  if ( stat == STAT_ALL )
    return true;

  // TODO: Probably needs more cases or potentially a more elegant solution here
  //       Just filter tertiaries for now since they are present on some DPS trinket use effects
  if ( stat == STAT_ANY_DPS )
  {
    return range::any_of( stat_buff->stats, []( auto elem ) {
      return elem.stat != STAT_LEECH_RATING && elem.stat != STAT_SPEED_RATING && elem.stat != STAT_AVOIDANCE_RATING;
    } );
  }

  for ( auto & elem : stat_buff->stats )
  {
    if ( elem.stat == stat )
      return true;
  }

  return false;
}

bool action_has_damage( const action_t* action )
{
  if ( !action )
    return false;

  // check direct damage
  if ( action->does_direct_damage() )
    return true;

  // check periodic damage
  if ( action->does_periodic_damage() )
    return true;

  // check impact action
  if ( action->impact_action && action_has_damage( action->impact_action ) )
    return true;

  // check tick action
  if ( action->tick_action )
  {
    if ( action_has_damage( action->tick_action ) )
      return true;

    // check tick action's impact action
    if ( action->tick_action->impact_action && action_has_damage( action->tick_action->impact_action ) )
      return true;
  }

  return false;
}
} // UNNAMED NAMESPACE

namespace unique_gear
{
// BracketSim: see ally_armor_shred. Declared where it is called (player.cpp, create_buffs).
void bracketsim_ally_armor_shred( player_t* p, util::string_view option )
{
  ally_armor_shred( p, option );
}
}  // namespace unique_gear

item_targetdata_initializer_t::item_targetdata_initializer_t( unsigned iid, util::span<const slot_e> s )
  : targetdata_initializer_t(), item_id( iid ), spell_id( 0 ), slots_( s.begin(), s.end() )
{
  active_fn = []( const special_effect_t* e ) { return e != nullptr; };
  debuff_fn = []( player_t*, const special_effect_t* e ) { return e->trigger(); };
}

item_targetdata_initializer_t::item_targetdata_initializer_t( unsigned sid, unsigned did )
  : targetdata_initializer_t(), item_id( 0 ), spell_id( sid )
{
  active_fn = []( const special_effect_t* e ) { return e != nullptr; };

  if ( did )
    debuff_fn = [ did ]( player_t* p, const special_effect_t* ) { return p->find_spell( did ); };
  else
    debuff_fn = []( player_t*, const special_effect_t* e ) { return e->trigger(); };
}

const special_effect_t* item_targetdata_initializer_t::find( player_t* p ) const
{
  if ( spell_id )
  {
    return unique_gear::find_special_effect( p, spell_id );
  }
  else
  {
    for ( slot_e slot : slots_ )
    {
      if ( p->items[ slot ].parsed.data.id == item_id )
      {
        return p->items[ slot ].parsed.special_effects[ 0 ];
      }
    }
  }

  return nullptr;
}

bool item_targetdata_initializer_t::init( player_t* p ) const
{
  // No need to check on pets/enemies
  if ( p->is_pet() || p->is_enemy() || p->type == HEALING_ENEMY )
    return false;

  return targetdata_initializer_t::init( p );
}

const special_effect_t* item_targetdata_initializer_t::effect( actor_target_data_t* td ) const
{
  return data[ td->source ];
}

/**
 * Initialize a special effect, based on a spell id. Returns true if the first
 * phase initialization succeeded, false otherwise. If the spell id points to a
 * spell that our system cannot support, also sets the special effect type to
 * SPECIAL_EFFECT_NONE.
 *
 * Note that the first phase initialization simply fills up special_effect_t
 * with relevant information for non-custom special effects. Second phase of
 * the initialization (performed by unique_gear::init) will instantiate the
 * proc callback, and relevant actions/buffs, or call a custom function to
 * perform the initialization.
 */
void unique_gear::initialize_special_effect( special_effect_t& effect, unsigned spell_id )
{
  player_t* p = effect.player;

  // Perform max level checking on the driver before anything.
  //
  // BracketSim: this guard could never fire. player_t::find_spell() ALREADY
  // applies the max_aura_level rule (player.cpp) and returns not_found() for a
  // driver the player has outlevelled - and not_found() reports
  // max_aura_level() == 0, so the test below was always false. The effect then
  // went on to initialize against a driver that does not exist.
  //
  // For a generic proc that is harmless: the "no spell data for the driver"
  // check further down disables it. A CUSTOM effect never reaches that check -
  // it is registered above and deferred - so it initialized and then failed
  // looking up its own action, which is where "could not find spell data for
  // Action 'ice_bomb'" came from. Three of the eight items in
  // fixtures/engine-cannot-simulate.json died exactly that way, and their
  // drivers' max_aura_level values (Ice Bomb 49, Chilling Nova 49) match the
  // measured break points precisely.
  //
  // So look the driver up WITHOUT the level filter, which is what this guard
  // always meant to do. An outlevelled proc is then correctly disabled, and the
  // item simulates as the stat stick it is in game.
  const spell_data_t* spell = dbc::find_spell( p, spell_id );
  if ( spell->max_aura_level() > 0 && as<unsigned>( p->level() ) > spell->max_aura_level() )
  {
    if ( p->sim->debug )
    {
      p->sim->out_debug.printf( "%s disabled effect %s, player level %d higher than maximum effect level %u", p->name(),
                                spell->name_cstr(), p->level(), spell->max_aura_level() );
    }
    effect.type = SPECIAL_EFFECT_NONE;
    return;
  }

  // Try to find the special effect from the custom effect database
  for ( const auto dbitem: find_special_effect_db_item( spell_id ) )
  {
    // Parse auxilary effect options before doing spell data based parsing
    if ( ! dbitem -> encoded_options.empty() )
    {
      std::string encoded_options = dbitem -> encoded_options;
      util::tolower( encoded_options );
      // Note, if the encoding parse fails (this should never ever happen),
      // we don't parse game client data either.
      special_effect::parse_special_effect_encoding( effect, encoded_options );
    }
    else if ( dbitem -> cb_obj )
    {
      // Check that the custom special effect initializer is valid. Invalid special effect
      // validators could be for example spec-specific initializers (see scoped_action_callback_t
      // and child classes derived off of it).
      if ( ! dbitem -> cb_obj -> valid( effect ) )
      {
        continue;
      }

      // Custom special effect initialization is deferred, and no parsing from spell data is done
      // automatically.
      if ( dbitem -> cb_obj )
      {
        effect.custom_init_object.push_back( dbitem -> cb_obj );
      }
    }
  }

  // Setup the driver always, though honoring any parsing performed in the first phase options.
  if ( effect.spell_id == 0 )
    effect.spell_id = spell_id;

  // Check the passive effects database. These are initialized in the first phase since they may affect player base
  // stats
  for ( const auto dbitem : find_passive_effect_db_item( spell_id ) )
  {
    // Check that a custom special effect initializer exists and is valid
    if ( !dbitem->cb_obj || !dbitem->cb_obj->valid( effect ) )
      continue;

    dbitem->cb_obj->initialize( effect );
    // Set as passive so second phase initialization doesn't happen
    effect.type = SPECIAL_EFFECT_PASSIVE;
  }

  // No further processing is necessary for passive effects.
  if ( effect.type == SPECIAL_EFFECT_PASSIVE )
    return;

  // Custom init found a valid initializer callback, this special effect will be initialized with it
  // later on
  if ( !effect.custom_init_object.empty() )
  {
    return;
  }

  // If the item is legendary, and it has an item effect, mandate that the item effect is actually
  // created through custom means. This is to prevent the automatic inference below to create
  // completely nonsensical special effects, when there is not enough client data to fully implement
  // the effect properly.
  //
  // This is mostly relevant for "simple looking" legendary effects such as Recurrent Ritual that
  // gets automatically inferred to affect all (warlock) spells globally.
  if ( effect.custom_init_object.empty() && effect.item &&
       effect.source == SPECIAL_EFFECT_SOURCE_ITEM &&
       effect.item->parsed.data.quality == ITEM_QUALITY_LEGENDARY )
  {
    if ( p -> sim -> debug )
    {
      p -> sim -> out_debug.printf( "Player %s no custom special effect initializer for item %s, "
                                    "spell %s (id=%u), disabling effect",
        p -> name(), effect.item -> name(), p -> find_spell( spell_id ) -> name_cstr(), spell_id );
    }
    effect.type = SPECIAL_EFFECT_NONE;
    return;
  }

  // No custom effect found, so ensure that we have spell data for the driver
  if ( p -> find_spell( effect.spell_id ) -> id() != effect.spell_id )
  {
    if ( p -> sim -> debug )
      p -> sim -> out_debug.printf( "Player %s unable to initialize special effect in item %s, spell identifier %u not found.",
          p -> name(), effect.item ? effect.item -> name() : "unknown", effect.spell_id );
    effect.type = SPECIAL_EFFECT_NONE;
    return;
  }

  // For generic procs, make sure we have a PPM, RPPM or Proc Chance available,
  // otherwise there's no point in trying to proc anything
  if ( effect.type == SPECIAL_EFFECT_EQUIP )
  {
    if (!special_effect::usable_proc( effect ))
    {
      effect.type = SPECIAL_EFFECT_NONE;

      // BracketSim (5 Nov 2026): an on-equip spell that only changes the wearer's own abilities ("Increases the damage
      // dealt by your Crusader Strike by 5%", "Reduces the cooldown of ...") is not a proc, so it used to be dropped.
      // The engine's passive-effect parser applies exactly those (tier sets and meta gems go through it), so a driver
      // that is nothing but such auras is parsed as a passive item effect instead. Legendaries never get here.
      const spell_data_t* d = p->find_spell( effect.spell_id );
      bool mods = false, other = false;
      for ( const auto& e : d->effects() )
      {
        if ( e.type() == E_NONE )
          continue;
        if ( e.type() != E_APPLY_AURA )
        {
          other = true;
          continue;
        }
        switch ( e.subtype() )
        {
          case A_ADD_FLAT_MODIFIER:
          case A_ADD_PCT_MODIFIER:
          case A_ADD_FLAT_LABEL_MODIFIER:
          case A_ADD_PCT_LABEL_MODIFIER:
            mods = true;
            break;
          case A_DUMMY:
          case A_PERIODIC_DUMMY:  // the Hellfire Citadel class trinkets carry an empty 10 sec one
            break;
          default:
            other = true;
            break;
        }
      }
      if ( mods && !other && d->proc_flags() == 0 && effect.source == SPECIAL_EFFECT_SOURCE_ITEM )
      {
        // A value that scales with the item ("Scales with Casting Item's Level") is read at the item's own level,
        // not the wearer's: it is fixed into the effect before parsing.
        for ( const auto& e : d->effects() )
        {
          if ( e.type() != E_APPLY_AURA || e.m_coefficient() == 0 || e.scaling_class() == 0 || !effect.item )
            continue;
          double v = e.average( effect.item );
          p->sim->print_debug( "{} item '{}' {} effect #{}: {} at item level {} (was {} at player level)", p->name(),
                               effect.item->name(), d->name_cstr(), e.index() + 1, v, effect.item->item_level(),
                               e.average( p ) );
          auto ov = const_cast<dbc_override_t*>( p->dbc_override );
          ov->register_effect( *p->dbc, e.id(), "coefficient", 0 );
          ov->register_effect( *p->dbc, e.id(), "scaling_class", 0 );
          ov->register_effect( *p->dbc, e.id(), "base_value", v );
        }
        d = p->find_spell( effect.spell_id );
        p->sim->print_debug( "{} item '{}' applies passive ability modifiers from {}", p->name(),
                             effect.item ? effect.item->name() : "?", *d );
        p->parse_passive_item_effect( d );
        effect.type = SPECIAL_EFFECT_PASSIVE;
      }
    }
  }

  // For generic use stuff, we need to have a proper buff or action that we can generate
  else if ( effect.type == SPECIAL_EFFECT_USE &&
            effect.buff_type() == SPECIAL_EFFECT_BUFF_NONE &&
            effect.action_type() == SPECIAL_EFFECT_ACTION_NONE )
  {
    effect.type = SPECIAL_EFFECT_NONE;
  }
}

// Second phase initialization, creates the proc callback object for generic on-equip special
// effects, or calls the custom initialization function given in the first phase initialization.
void unique_gear::initialize_special_effect_2( special_effect_t* effect )
{
  if ( effect->type == SPECIAL_EFFECT_PASSIVE )
    return;

  if ( effect -> custom_init || !effect -> custom_init_object.empty() )
  {
    if ( effect -> custom_init )
    {
      effect -> custom_init( *effect );
    }
    else
    {
      range::for_each( effect -> custom_init_object, [ effect ]( scoped_callback_t* cb ) {
        cb -> initialize( *effect );
      } );
    }

    // Allow class modules to adjust the special_effect_t object generated by the core
    // special effect registry, if they want.
    effect->player->init_special_effect( *effect );
  }
  else if ( effect -> type == SPECIAL_EFFECT_EQUIP )
  {
    // Ensure we are not accidentally initializing a generic special effect multiple times
    bool exists = effect -> player -> callbacks.has_callback( [ effect ]( const action_callback_t* cb ) {
      auto dbc_cb = dynamic_cast<const dbc_proc_callback_t*>( cb );
      if ( dbc_cb == nullptr )
      {
        return false;
      }

      // Special effects are unique, and have an 1:1 relationship with (dbc proc) callbacks. Pointer
      // comparison here is enough to ensure that no special_effect_t object gets more than one
      // dbc_proc_callback_t object.
      return &( dbc_cb -> effect ) == effect;
    } );

    if ( exists )
    {
      return;
    }

    // Allow class modules to adjust the special_effect_t object generated by the core
    // special effect registry, if they want.
    effect->player->init_special_effect( *effect );

    // BracketSim: Landslide on a Demon Hunter follows its log (item::landslide_dh). Mongoose takes the same rule - its own
    // hand's hits, Blade Dance/Death Sweep/Felblade hits and Demon Blades (the author, 12 Oct 2026) - at its own 1 PPM; the 1.30
    // PPM was measured for Landslide only.
    if ( effect->item && effect->player->type == DEMON_HUNTER && ( effect->spell_id == 74245 || effect->spell_id == 28093 ) )
    {
      item::landslide_dh( *effect, effect->spell_id == 74245 ? 1.30 : 1.0 );
      return;
    }

    if ( effect -> item )
    {
      new dbc_proc_callback_t( effect -> item, *effect );
    }
    else
    {
      new dbc_proc_callback_t( effect -> player, *effect );
    }
  }
}

void unique_gear::initialize_racial_effects( player_t* player )
{
  if ( player->race == RACE_NONE )
  {
    return;
  }

  if ( !util::race_id( player->race ) )
  {
    return;
  }

  // Iterate over all race spells for the player
  for ( const auto* entry : player->dbc->racial_spell( player->type, player->race ) )
  {
    auto spell = dbc::find_spell( player, entry->spell_id );
    if ( !spell || !spell->ok() )
    {
      continue;
    }

    special_effect_t effect( player );
    effect.source = SPECIAL_EFFECT_SOURCE_RACE;
    unique_gear::initialize_special_effect( effect, spell->id() );
    if ( !effect.is_custom() )
    {
      continue;
    }

    player->sim->print_debug( "Player {} initialized racial spell {} (id={}, class_mask={:#08x})",
      player->name(), spell->name_cstr(), spell->id(), entry->mask_class );

    player->special_effects.push_back( new special_effect_t( effect ) );
  }
}

void unique_gear::initialize_expansion_trait_effects( player_t* player, std::string_view talents_str )
{
  if ( !player || talents_str.empty() )
    return;

  for ( auto entry : util::string_split<std::string_view>( talents_str, "/" ) )
  {
    auto split = util::string_split<std::string_view>( entry, ":" );
    auto _trait = split[ 0 ];
    // auto _rank = split.size() > 1 ? split[ 1 ] : "1"; ignored for now

    unsigned spell_id;

    if ( util::is_number( _trait ) )
      spell_id = trait_data_t::find( util::to_unsigned( _trait ), player->is_ptr() )->id_spell;
    else
      spell_id = trait_data_t::find( talent_tree::EXPANSION, _trait, 0, SPEC_NONE, player->is_ptr(), true )->id_spell;

    if ( !spell_id )
      throw sc_invalid_player_argument( fmt::format( "Unable to find expansion talent '{}'.", _trait ) );

    special_effect_t _effect( player );
    _effect.spell_id = spell_id;

    unique_gear::initialize_special_effect( _effect, spell_id );

    player->special_effects.push_back( new special_effect_t( _effect ) );
  }
}

// ==========================================================================
// unique_gear::init
// ==========================================================================

void unique_gear::init( player_t* p )
{
  if ( p->is_pet() || p->is_enemy() )
    return;

  for ( size_t i = 0; i < p->items.size(); i++ )
  {
    item_t& item = p->items[ i ];

    for ( size_t j = 0; j < item.parsed.special_effects.size(); j++ )
    {
      special_effect_t* effect = item.parsed.special_effects[ j ];

      p->sim->print_debug( "Initializing item-based special effect {}", *effect );

      initialize_special_effect_2( effect );
    }
  }

  // Generic special effects, bound to no specific item
  for ( size_t i = 0; i < p->special_effects.size(); i++ )
  {
    special_effect_t* effect = p->special_effects[ i ];

    p->sim->print_debug( "Initializing generic special effect {}", *effect );

    initialize_special_effect_2( effect );
  }
}

// Base class for item effect expressions, finds all the special effects in the
// listed slots
struct item_effect_base_expr_t : public expr_t
{
  std::vector<const special_effect_t*> effects;

  item_effect_base_expr_t( player_t& player, const std::vector<slot_e>& slots, util::string_view full_expression ) :
    expr_t( full_expression )
  {
    const special_effect_t* e = nullptr;

    for (auto slot : slots)
    {
      e = player.items[ slot ].special_effect( SPECIAL_EFFECT_SOURCE_NONE, SPECIAL_EFFECT_EQUIP );
      if ( e && e -> source != SPECIAL_EFFECT_SOURCE_NONE )
        effects.push_back( e );

      e = player.items[ slot ].special_effect( SPECIAL_EFFECT_SOURCE_NONE, SPECIAL_EFFECT_USE );
      if ( e && e -> source != SPECIAL_EFFECT_SOURCE_NONE )
        effects.push_back( e );
    }
  }
};

// Base class for expression-based item expressions (such as buff, or cooldown
// expressions). Implements the behavior of expression evaluation.
struct item_effect_expr_t : public item_effect_base_expr_t
{
  std::vector<std::unique_ptr<expr_t>> exprs;

  item_effect_expr_t( player_t& player, const std::vector<slot_e>& slots, util::string_view full_expression ) :
    item_effect_base_expr_t( player, slots, full_expression )
  { }

  // Evaluates automatically to the maximum value out of all expressions, may
  // not be wanted in all situations. Best case? We should allow internal
  // operators here somehow
  double evaluate() override
  {
    double result = 0;
    for (auto&& expr : exprs)
    {
      double r = expr -> eval();
      if ( r > result )
        result = r;
    }

    return result;
  }

  bool is_constant() override
  {
    return exprs.empty();
  }
};

// Buff based item expressions, creates buff expressions for the items from user input
struct item_buff_expr_t : public item_effect_expr_t
{
  item_buff_expr_t( player_t& player, const std::vector<slot_e>& slots, stat_e s, bool stacking,
                    util::string_view expr_str )
    : item_effect_expr_t( player, slots, expr_str )
  {
    for ( auto e : effects )
    {
      auto _list = e->buff_list;  // make a copy
      if ( auto _buff = buff_t::find( &player, e->name() ); _buff && !range::contains( _list, _buff ) )
        _list.push_back( _buff );

      for ( auto b : _list )
      {
        if ( buff_has_stat( b, s ) && ( !stacking || ( stacking && b->max_stack() > 1 ) ) )
        {
          if ( auto expr_obj = buff_t::create_expression( b->name(), expr_str, *b ) )
            exprs.push_back( std::move( expr_obj ) );
        }
      }
    }
  }
};

struct item_buff_exists_expr_t : public item_effect_expr_t
{
  double v;

  item_buff_exists_expr_t( player_t& player, const std::vector<slot_e>& slots, stat_e s,
                           util::string_view full_expression )
    : item_effect_expr_t( player, slots, full_expression ), v( 0 )
  {
    for ( auto e : effects )
    {
      auto _list = e->buff_list;  // make a copy
      if ( auto _buff = buff_t::find( &player, e->name() ); _buff && !range::contains( _list, _buff ) )
        _list.push_back( _buff );

      for ( auto b : _list )
      {
        if ( buff_has_stat( b, s ) )
        {
          v = 1;
          break;
        }
      }

      if ( v == 1 )
        break;
    }
  }

  bool is_constant() override
  {
    return true;
  }

  double evaluate() override
  { return v; }
};

// Cooldown based item expressions, creates cooldown expressions for the items
// from user input
struct item_cooldown_expr_t : public item_effect_expr_t
{
  item_cooldown_expr_t( player_t& player, const std::vector<slot_e>& slots, util::string_view expr, util::string_view full_expression ) :
    item_effect_expr_t( player, slots, full_expression )
  {
    for (auto e : effects)
    {
      if ( e -> cooldown() != timespan_t::zero() )
      {
        cooldown_t* cd = player.get_cooldown( e -> cooldown_name() );
        if ( auto expr_obj = cd -> create_expression( expr ) )
          exprs.push_back( std::move(expr_obj) );
      }
    }
  }
};

struct item_cast_time_expr_t : public item_effect_expr_t
{
  double v = 0;

  item_cast_time_expr_t( player_t& player, const std::vector<slot_e>& slots, util::string_view full_expression ) :
    item_effect_expr_t( player, slots, full_expression ), v( 0 )
  {
    for (auto e : effects)
    {
      if ( e -> execute_action )
      {
        if ( e->execute_action->channeled )
        {
          v = e->execute_action->dot_duration.total_seconds();
        }
        else
        {
          v = e->execute_action->base_execute_time.value().total_seconds();
        }
        break;
      }
    }
  }

  bool is_constant() override
  {
    return true;
  }

  double evaluate() override
  { return v; }
};

struct item_ready_expr_t : public item_effect_base_expr_t
{
  item_ready_expr_t( player_t& player, const std::vector<slot_e>& slots, util::string_view full_expression ) :
    item_effect_base_expr_t( player, slots, full_expression )
  {
  }

  double evaluate() override
  {
    for ( auto e : effects )
    {
      if ( e -> cooldown_group_duration() != timespan_t::zero() )
      {
        cooldown_t* cd = e->player->get_cooldown( e -> cooldown_group_name() );
        if ( !cd -> up() )
          return 0;
      }
      if ( e -> cooldown() != timespan_t::zero() )
      {
        cooldown_t* cd = e->player->get_cooldown( e -> cooldown_name() );
        if ( !cd -> up() )
          return 0;
      }
    }

    return 1;
  }

  bool is_constant() override
  {
    return effects.empty();
  }
};

struct item_is_expr_t : public expr_t
{
  double is = 0;

  item_is_expr_t( player_t& player, const std::vector<slot_e>& slots, util::string_view item_name )
    : expr_t( "item_is_expr" )
  {
    for ( auto slot : slots )
    {
      if ( player.items[ slot ].name() == item_name )
        is = 1;
    }
  }

  bool is_constant() override
  {
    return true;
  }

  double evaluate() override
  {
    return is;
  }
};

struct item_lvl_expr_t : public item_effect_expr_t
{
  double ilvl;
  item_lvl_expr_t( player_t& player, const std::vector<slot_e>& slots, util::string_view full_expression )
    : item_effect_expr_t( player, slots, full_expression )
  {
    for (auto slot : slots)
    {
      ilvl = player.items[ slot ].item_level();
    }
  }

  bool is_constant() override
  {
    return true;
  }

  double evaluate() override
  {
    return ilvl;
  }
};

struct item_cooldown_exists_expr_t : public item_effect_expr_t
{
  double v;

  item_cooldown_exists_expr_t( player_t& player, const std::vector<slot_e>& slots, util::string_view full_expression ) :
    item_effect_expr_t( player, slots, full_expression ), v( 0 )
  {
    for (auto e : effects)
    {
      if ( e->cooldown() != timespan_t::zero() )
      {
        v = 1;
        break;
      }
    }
  }

  bool is_constant() override
  {
    return true;
  }

  double evaluate() override
  { return v; }
};

struct item_has_use_expr_t : public item_effect_expr_t
{
  double v;
  bool has_use;
  bool has_buff;
  bool has_damage;

  item_has_use_expr_t( player_t& player, const std::vector<slot_e>& slots, std::string_view full_expression,
                       bool check_buff, bool check_damage )
    : item_effect_expr_t( player, slots, full_expression ),
      v( 0 ),
      has_use( false ),
      has_buff( false ),
      has_damage( false )
  {
    for ( auto e : effects )
    {
      if ( e->type == SPECIAL_EFFECT_USE )
      {
        has_use = true;
        break;
      }
    }

    if ( check_buff )
    {
      for ( auto e : effects )
      {
        // Check has_use_buff override
        if ( e->has_use_buff_override )
        {
          has_buff = true;
          break;
        }

        // Check if there is a stat set on the special effect
        if ( stat_fits_criteria( e->stat, STAT_ANY_DPS ) )
        {
          has_buff = true;
          break;
        }

        // Check if the special effect has a suitable buff effect
        for ( size_t i = 1, i_end = e->trigger()->effect_count(); i <= i_end; i++ )
        {
          if ( has_buff )
            break;

          const spelleffect_data_t& effect = e->trigger()->effectN( i );
          if ( effect.id() == 0 )
            continue;

          if ( stat_fits_criteria( e->stat_buff_type( effect ), STAT_ANY_DPS ) )
          {
            has_buff = true;
            break;
          }

          // Check if an effect triggers something with a suitable buff effect
          if ( effect.trigger() )
          {
            for ( size_t j = 1, j_end = effect.trigger()->effect_count(); j <= j_end; j++ )
            {
              const spelleffect_data_t& trigger_effect = effect.trigger()->effectN( j );
              if ( trigger_effect.id() == 0 )
                continue;

              if ( stat_fits_criteria( e->stat_buff_type( trigger_effect ), STAT_ANY_DPS ) )
              {
                has_buff = true;
                break;
              }
            }
          }
        }

        // Check if the special effect created a suitable buff
        buff_t* b = buff_t::find( &player, e->name() );
        if ( buff_has_stat( b, STAT_ANY_DPS ) )
        {
          has_buff = true;
          break;
        }
      }
    }

    if ( check_damage )
    {
      for ( auto e : effects )
      {
        // check has_use_damage override
        if ( e->has_use_damage_override )
        {
          has_damage = true;
          break;
        }

        // check if action name exists
        action_t* a = player.find_action( e->name() );
        if ( action_has_damage( a ) )
        {
          has_damage = true;
          break;
        }

        // check any custom execute_action
        if ( action_has_damage( e->execute_action ) )
        {
          has_damage = true;
          break;
        }

        // check any auto-parsed actions
        if ( e->is_offensive_spell_action() || e->is_attack_action() )
        {
          has_damage = true;
          break;
        }
      }
    }

    if ( has_use && ( has_buff || !check_buff ) && ( has_damage || !check_damage ) )
      v = 1;
  }

  bool is_constant() override
  {
    return true;
  }

  double evaluate() override
  {
    return v;
  }
};

struct item_cooldown_category_expr_t : public item_effect_base_expr_t
{
  item_cooldown_category_expr_t( player_t& player, const std::vector<slot_e>& slots,
                                 util::string_view full_expression )
    : item_effect_base_expr_t( player, slots, full_expression )
  {
  }

  bool is_constant() override
  {
    return true;
  }

  double evaluate() override
  {
    for ( auto effect : effects )
      if ( auto cd_group = effect->cooldown_group(); cd_group )
        return cd_group;
    return 0.0;
  }
};

/**
 * Create "trinket" expressions, or anything relating to special effects.
 *
 * Note that this method returns zero (nullptr) when it cannot create an
 * expression.  The callee (player_t::create_expression) will handle unknown
 * expression processing.
 *
 * Trinket expressions are of the form:
 * trinket[.1|2|name].(has_|)(stacking_|)proc.<stat>.<buff_expr> OR
 * trinket[.1|2|name].(has_|)cooldown.<cooldown_expr>
 */
std::unique_ptr<expr_t> unique_gear::create_expression( player_t& player, util::string_view name_str )
{
  enum proc_expr_e
  {
    PROC_EXISTS,
    PROC_ENABLED,
    PROC_READY
  };

  enum proc_type_e
  {
    PROC_STAT,
    PROC_STACKING_STAT,
    PROC_COOLDOWN,
  };

  unsigned int ptype_idx = 1;
  unsigned int stat_idx = 2;
  unsigned int expr_idx = 3;
  enum proc_expr_e pexprtype = PROC_ENABLED;
  enum proc_type_e ptype = PROC_STAT;
  stat_e stat = STAT_NONE;
  std::vector<slot_e> slots;

  auto splits = util::string_split<util::string_view>( name_str, "." );

  // Hyperthread Wristwraps
  if ( splits[ 0 ] == "hyperthread_wristwraps" )
  {
    if ( auto a = player.find_action( "hyperthread_wristwraps" ) )
    {
      return a->create_expression( name_str );
    }
  }

  if ( splits.size() < 2 )
  {
    return nullptr;
  }

  if ( util::is_number( splits[ 1 ] ) )
  {
    if ( splits[ 1 ] == "1" )
    {
      slots.push_back( SLOT_TRINKET_1 );
    }
    else if ( splits[ 1 ] == "2" )
    {
      slots.push_back( SLOT_TRINKET_2 );
    }
    else
      return nullptr;
    ptype_idx++;

    stat_idx++;
    expr_idx++;
  }
  // Try to find trinket.<trinketname>
  else if ( !splits[ 1 ].empty() )
  {
    auto item = player.find_item_by_name( splits[ 1 ] );
    if ( item && ( item->slot == SLOT_TRINKET_1 || item->slot == SLOT_TRINKET_2 ) )
    {
      slots.push_back( item->slot );
    }
    // If the item is not found, return an always false expression instead of erroring out
    else
    {
      return expr_t::create_constant( "trinket-named-expr", 0 );
    }

    ptype_idx++;

    stat_idx++;
    expr_idx++;
  }
  // No positional parameter given so check both trinkets
  else
  {
    slots.push_back( SLOT_TRINKET_1 );
    slots.push_back( SLOT_TRINKET_2 );
  }

  if ( splits.size() <= ptype_idx )
  {
    throw std::invalid_argument(
      fmt::format( "'{}' parts required, only '{}' provided.", ptype_idx + 1, splits.size() ) );
  }

  if ( util::str_compare_ci( splits[ ptype_idx ], "is" ) )
  {
    return std::make_unique<item_is_expr_t>( player, slots, splits[ expr_idx - 1 ] );
  }

  if ( util::str_compare_ci( splits[ ptype_idx ], "ilvl" ) )
  {
    return std::make_unique<item_lvl_expr_t>( player, slots, name_str );
  }

  if ( util::str_prefix_ci( splits[ ptype_idx ], "has_use" ) )
  {
    bool check_buff = false;
    bool check_damage = false;

    if ( util::str_in_str_ci( splits[ ptype_idx ], "buff" ) )
      check_buff = true;
    else if ( util::str_in_str_ci( splits[ ptype_idx ], "damage" ) )
      check_damage = true;

    return std::make_unique<item_has_use_expr_t>( player, slots, name_str, check_buff, check_damage );
  }

  if ( util::str_compare_ci( splits[ ptype_idx ], "cast_time" ) )
  {
    return std::make_unique<item_cast_time_expr_t>( player, slots, name_str );
  }

  if ( util::str_prefix_ci( splits[ ptype_idx ], "has_" ) )
    pexprtype = PROC_EXISTS;
  else if ( util::str_prefix_ci( splits[ ptype_idx ], "ready_" ) )
    pexprtype = PROC_READY;

  if ( util::str_in_str_ci( splits[ ptype_idx ], "cooldown" ) )
  {
    ptype = PROC_COOLDOWN;
    // Cooldowns dont have stat type for now
    expr_idx--;
  }

  if ( util::str_in_str_ci( splits[ ptype_idx ], "stacking_" ) )
    ptype = PROC_STACKING_STAT;

  if ( ptype != PROC_COOLDOWN )
  {
    if ( splits.size() <= stat_idx )
    {
      throw std::invalid_argument(
        fmt::format( "'{}' parts required, only '{}' provided.", stat_idx + 1, splits.size() ) );
    }
    // Use "all stat" to indicate "any" ..
    if ( util::str_compare_ci( splits[ stat_idx ], "any" ) )
      stat = STAT_ALL;
    else if ( util::str_compare_ci( splits[ stat_idx ], "any_dps" ) )
      stat = STAT_ANY_DPS;
    else
    {
      stat = util::parse_stat_type( splits[ stat_idx ] );
      if ( stat == STAT_NONE )
      {
        throw std::invalid_argument( fmt::format( "Invalid stat '{}'.", splits[ stat_idx ] ) );
      }
    }
  }

  if ( pexprtype == PROC_ENABLED && ptype != PROC_COOLDOWN && splits.size() >= 4 )
  {
    if ( splits.size() <= expr_idx )
    {
      throw std::invalid_argument(
        fmt::format( "'{}' parts required, only '{}' provided.", expr_idx + 1, splits.size() ) );
    }
    return std::make_unique<item_buff_expr_t>( player, slots, stat, ptype == PROC_STACKING_STAT, splits[ expr_idx ] );
  }
  else if ( pexprtype == PROC_ENABLED && ptype == PROC_COOLDOWN && splits.size() >= 3 )
  {
    return std::make_unique<item_cooldown_expr_t>( player, slots, splits[ expr_idx ], name_str );
  }
  else if ( pexprtype == PROC_EXISTS )
  {
    if ( ptype != PROC_COOLDOWN )
    {
      return std::make_unique<item_buff_exists_expr_t>( player, slots, stat, name_str );
    }
    else
    {
      return std::make_unique<item_cooldown_exists_expr_t>( player, slots, name_str );
    }
  }
  else if ( pexprtype == PROC_READY )
  {
    return std::make_unique<item_ready_expr_t>( player, slots, name_str );
  }

  if ( util::str_compare_ci (splits[ ptype_idx ], "cooldown_category" ) )
    return std::make_unique<item_cooldown_category_expr_t>( player, slots, name_str );

  throw std::invalid_argument( fmt::format( "Invalid unique gear expression '{}'.", splits.back() ) );
}

namespace unique_gear
{
  void proc_resource_t::__initialize()
  {
    may_miss = may_dodge = may_parry = may_block = harmful = false;
    target = player;

    for ( size_t i = 1; i <= data().effect_count(); i++ )
    {
      const spelleffect_data_t& eff = data().effectN( i );

      // BracketSim: this action is not always carried by an item.
      // special_effect_t::initialize_resource_action() passes
      //
      //     source == SPECIAL_EFFECT_SOURCE_ITEM ? item : nullptr
      //
      // so an ENCHANT or GEM whose proc restores a resource arrives here with a
      // null item, and spelleffect_data_t::average( const item_t* ) guards that
      // with an assert - which is compiled out of a release build, leaving
      // `item->player` to dereference null. Insightful Earthstorm Diamond (gem
      // 25901) and Insightful Earthsiege Diamond (gem 41401) both restore mana
      // on spellcast, and both killed the process with 0xC0000005 before any
      // output was written.
      //
      // Falling back to the player-scaled value is not a compromise: average(
      // item ) itself returns average( item->player ) for any spell without the
      // "Scales with Casting Item's Level" attribute, and with no item there is
      // no item level to scale from. Mana Restore (32848) scales off the
      // Food/Gems attribute table, which is a player-level lookup either way.
      const auto amount = [ & ]( const spelleffect_data_t& e ) {
        return item ? e.average( item ) : e.average( player );
      };

      if ( eff.type() == E_ENERGIZE )
      {
        gain_da = amount( eff );
        gain_resource = eff.resource_gain_type();
      }
      else if ( eff.type() == E_APPLY_AURA && eff.subtype() == A_PERIODIC_ENERGIZE )
      {
        gain_ta = amount( eff );
        gain_resource = eff.resource_gain_type();
      }
    }

    gain = player->get_gain(name());
  }

std::vector<special_effect_db_item_t> __special_effect_db, __fallback_effect_db, __passive_effect_db;

bool class_scoped_callback_t::valid(const special_effect_t& effect) const
{
  assert(effect.player);

  if (!class_.empty() && range::find(class_, effect.player->type) == class_.end())
  {
    return false;
  }

  if (!spec_.empty() && range::find(spec_, effect.player->specialization()) == spec_.end())
  {
    return false;
  }

  return true;
}

void proc_attack_t::override_data(const special_effect_t& e)
{
  super::override_data(e);

  if ((e.override_result_es_mask & RESULT_DODGE_MASK))
  {
    this->may_dodge = e.result_es_mask & RESULT_DODGE_MASK;
  }

  if ((e.override_result_es_mask & RESULT_PARRY_MASK))
  {
    this->may_parry = e.result_es_mask & RESULT_PARRY_MASK;
  }
}

} // unique_gear

wrapper_callback_t::wrapper_callback_t( custom_cb_t cb_, wowv_t min_, wowv_t max_ )
  : scoped_callback_t(), cb( std::move( cb_ ) ), min_build( min_ ), max_build( max_ )
{}

bool wrapper_callback_t::valid( const special_effect_t& effect ) const
{
  return effect.player->dbc->wowv() >= min_build && effect.player->dbc->wowv() < max_build;
}

void wrapper_callback_t::initialize( special_effect_t& effect )
{
  cb( effect );
}

static unique_gear::special_effect_set_t do_find_special_effect_db_item(
    const std::vector<special_effect_db_item_t>& db, unsigned spell_id )
{
  special_effect_set_t entries;

  auto it = range::lower_bound( db, spell_id, {}, &special_effect_db_item_t::spell_id );

  if ( it == db.end() || it -> spell_id != spell_id )
  {
    return { };
  }

  while ( it != db.end() && it -> spell_id == spell_id )
  {
    // If there's an encoded option string, just return it straight up
    if ( ! it -> encoded_options.empty() )
    {
      return { &( *it ) };
    }

    assert( it -> cb_obj );

    // Push all callback-based initializers of the same priority into the vector
    if ( entries.empty() || it -> cb_obj -> priority == entries.front() -> cb_obj -> priority )
    {
      entries.push_back( &( *it ) );
    }
    else
    {
      break;
    }

    it++;
  }

  return entries;
}

static special_effect_set_t find_fallback_effect_db_item( unsigned spell_id )
{ return do_find_special_effect_db_item( __fallback_effect_db, spell_id ); }

special_effect_set_t unique_gear::find_special_effect_db_item( unsigned spell_id )
{ return do_find_special_effect_db_item( __special_effect_db, spell_id ); }

special_effect_set_t unique_gear::find_passive_effect_db_item( unsigned spell_id )
{ return do_find_special_effect_db_item( __passive_effect_db, spell_id ); }

void unique_gear::add_effect( const special_effect_db_item_t& dbitem )
{
  // Passive special effects are processed during first phase initialization so aren't added to __special_effect_db if
  // they have a custom initializer.
  if ( dbitem.passive && dbitem.cb_obj )
    __passive_effect_db.push_back( dbitem );
  else
    __special_effect_db.push_back( dbitem );

  if ( dbitem.fallback )
    __fallback_effect_db.push_back( dbitem );
}

void unique_gear::register_special_effect( unsigned spell_id, custom_cb_t init_callback, bool fallback, bool passive,
                                           wowv_t min_build, wowv_t max_build )
{
  special_effect_db_item_t dbitem;
  dbitem.spell_id = spell_id;
  dbitem.cb_obj = new wrapper_callback_t( std::move( init_callback ), min_build, max_build );
  dbitem.fallback = fallback;
  dbitem.passive = passive;
  add_effect( dbitem );
}

void unique_gear::register_special_effect( std::initializer_list<unsigned> spell_ids, custom_cb_t init_callback,
                                           bool fallback, bool passive, wowv_t min_build, wowv_t max_build )
{
  for ( auto id : spell_ids )
    register_special_effect( id, init_callback, fallback, passive, min_build, max_build );
}

void unique_gear::register_special_effect( unsigned spell_id, const char* encoded_str )
{
  special_effect_db_item_t dbitem;
  dbitem.spell_id = spell_id;
  dbitem.encoded_options = encoded_str;

  __special_effect_db.push_back( dbitem );
}

bool unique_gear::create_fallback_buffs( const special_effect_t& effect, const std::vector<util::string_view>& names )
{
  if ( effect.source != SPECIAL_EFFECT_SOURCE_FALLBACK )
    return false;

  for ( auto name : names )
    buff_t::make_fallback( effect.player, name, effect.player );

  return true;
}

void unique_gear::init_feast( special_effect_t& effect, std::initializer_list<std::pair<stat_e, int>> stat_map )
{
  effect.stat = effect.player->convert_hybrid_stat( STAT_STR_AGI_INT );

  for ( auto&& stat : stat_map )
  {
    if ( stat.first == effect.stat )
    {
      effect.trigger_spell_id = stat.second;
      break;
    }
  }
  effect.stat_amount = effect.player->find_spell( effect.trigger_spell_id )->effectN( 1 ).average( effect.player );
}

void unique_gear::DISABLED_EFFECT( special_effect_t& effect )
{
  effect.type = SPECIAL_EFFECT_NONE;
}

// BracketSim legacy compatibility: procs whose real trigger this sim cannot
// represent, and which therefore fire CONSTANTLY if left alone.
//
// the author, 10 September 2026: "a test character level 30 the dropimizer said a trinket
// from magtheridon is better which is NOT true."
//
// Eye of Magtheridon, item 28789, ItemEffect 34749 "Recurring Power". The
// game's own description is:
//
//   "Grants increased spell power for 10 sec when one of your spells is
//    RESISTED."
//
// but the DBC row carries none of that condition. What it carries is:
//
//   Proc Chance : 100%
//   Proc Flags  : Magic Hostile Spell
//
// because "is resisted" was scripted, not encoded. So the generic on-equip
// handler does exactly what the data says and procs it on EVERY hostile spell,
// at 100%, stacking to ten. Measured on the author's level 30 Discipline priest:
// recurring_power sat at 99.59% uptime, refreshed 250 times in a 300 second
// fight, and made an item level 38 trinket beat his item level 45 pair by 12%.
//
// It cannot fire in reality. Spell resistance as a damage-reduction mechanic is
// gone from the modern game, and SimulationCraft models no "resisted" result at
// all - there is miss, dodge, parry, block and crit, and nothing this proc could
// key on. A proc whose trigger is unrepresentable belongs at zero, not at 100%.
// Modelling it as always-on is the fabricated number; modelling it as never is
// the honest one.
//
// Registered rather than deleted so the item still equips and still gives its
// stats, and so the reason travels with the code.
void unique_gear::UNREPRESENTABLE_TRIGGER( special_effect_t& effect )
{
  effect.type = SPECIAL_EFFECT_NONE;
}

/**
 * Master list of special effects in Simulationcraft.
 *
 * This list currently contains custom procs and procs where game client data
 * is either incorrect (so we can override values), or incomplete (so we can
 * help the automatic creation process on the simc side).
 *
 * Each line in the array corresponds to a specific spell (a proc driver spell,
 * or an "on use" spell) in World of Warcraft. There are several sources for
 * special effects:
 * 1) Items (Use, Equip, Chance on hit)
 * 2) Enchants, and profession specific enchants
 * 3) Engineering special effects (tinkers, ranged enchants)
 * 4) Gems
 *
 * Blizzard does not discriminate between the different types, nor do we
 * anymore. Each spell can be mapped to a special effect in the simc client.
 * Each special effect is fed to a new proc callback object
 * (dbc_proc_callback_t) that handles the initialization of the proc, and in
 * generic proc cases, the initialization of the buffs/actions.
 *
 * Each entry contains three fields:
 * 1) The spell ID of the effect. You can find these from third party websites
 *    by clicking on the generated link in item tooltip.
 * 2) Currently a c-string of "additional options" given for a special effect.
 *    This includes the forementioned fixes of incorrect values, and "help" to
 *    drive the automatic special effect generation process. Case insensitive.
 * 3) A callback to a custom initialization function. The function is of the
 *    form: void custom_function_of_awesome( special_effect_t& effect,
 *                                           const item_t& item,
 *                                           const special_effect_db_item_t& dbitem )
 *    Where 'effect' is the effect being created, 'item' is the item that has
 *    the special effect, and 'dbitem' is the database entry itself.
 *
 * Now, special effect creation in this new system is currently a two phase
 * process. First, the special_effect_t struct for the special effect is filled
 * with enough information to initialize the proc (for generic procs, a driver
 * spell id is sufficient), and any options given in this list (through the
 * additional options). For custom special effects, the first phase simply
 * creates a stub special_effect_t object, and no game client data is processed
 * at this time.
 *
 * The second phase of the creation process is responsible for instantiating
 * the necessary action_callback_t object (simc procs), and whatever buffs, or
 * actions are required for the proc. This is also when custom callbacks get
 * called.
 *
 * Note: The special effect initialization process is now unified for all types
 * of special effects, we no longer discriminate between item, enchant, tinker,
 * or gem based special effects.
 *
 * Note2: Enchants, addons, and possibly gems will have a separate translation
 * table in sc_enchant.cpp that maps "user given" names of enchants
 * (enchant=dancing_steel), to in game data, so we can properly initialize the
 * correct spells here. Most of the enchants etc., are automatically
 * identified.  The table will only have the "non standard" user strings we
 * currently use, and whatever else we will use in the future.
 */
void unique_gear::register_special_effects()
{
  // Register legion special effects
  register_special_effects_legion();
  // Register azerite special effects
  azerite::register_azerite_powers();
  register_special_effects_bfa();
  shadowlands::register_special_effects();
  dragonflight::register_special_effects();
  thewarwithin::register_special_effects();
  midnight::register_special_effects();

  /* Legacy Effects, pre-5.0 */
  register_special_effect( 1294326, pulse_seekers_oculus ); /* Pulse Seeker's Oculus 274495 - its always-on Mastery */
  register_special_effect( 128853,  manipulators_talisman ); /* Manipulator's Talisman 86529 - pet attacks, 10%, +50% as Nature (capped) */
  // BracketSim 1 Nov 2026: bracketsim_shattered_sun=aldor|scryer picks the version (shattered_sun_pendant).
  register_special_effect( 45481,  shattered_sun_pendant ); /* Shattered Sun Pendant of Acumen */
  register_special_effect( 45482,  shattered_sun_pendant ); /* Shattered Sun Pendant of Might */
  register_special_effect( 45483,  shattered_sun_pendant ); /* Shattered Sun Pendant of Resolve */
  register_special_effect( 45484,  shattered_sun_pendant ); /* Shattered Sun Pendant of Restoration */
  register_special_effect( 57345,  item::darkmoon_card_greatness        );
  register_special_effect( 71519,  item::deathbringers_will             );
  register_special_effect( 71562,  item::deathbringers_will             );
  // Eye of Magtheridon: its "when one of your spells is resisted" condition
  // is not in the data, so the row reads as 100% on every hostile spell.
  register_special_effect( 34749,  UNREPRESENTABLE_TRIGGER               );
  register_special_effect( 62459,  item::chains_of_ice_runic_power       );
  // BRACKETSIM: effects whose driver carries the whole proc and no pointer to
  // the buff or action it applies.
  //
  // Matrix Restabilizer is the clean case. Driver 97138 has the rate (20%), the
  // internal cooldown (105s) and the proc flags (white and yellow melee and
  // ranged). What it does not have is a trigger spell, so
  // `special_effect_t::trigger()` falls back to the driver, the driver has no
  // stat effects, and the engine reports "No constructible buff or action" and
  // builds nothing. The item then simulates as a plain stat stick.
  //
  // The buff id is not guessed. Blizzard's own description of each driver names
  // it - "granting $97139s1 critical strike" - and every id below was read out
  // of the driver's description text, checked to be a real spell, and checked to
  // carry either a stat aura or a damage effect before it was written here.
  // `plan-effect-triggers.mjs` in bracketsim-local does that and prints these
  // lines; `test-results/effect-trigger-plan.json` is its working.
  //
  // Nothing about the RATE is invented: the driver keeps its own chance, icd and
  // flags. This only tells the generic builder what to build.
  register_special_effect( 67702,   item::deaths_verdict ); /* Death's Verdict - Paragon */
  register_special_effect( 67771,   item::deaths_verdict ); /* Death's Verdict (heroic) */
  register_special_effect( 67712,   reign_of_the_unliving ); /* Reign of the Unliving - Pillar of Flame */
  register_special_effect( 67738,   window_of_stacks_on_use ); /* Victor's Call / Vengeance of the Forsaken - Rising Fury */
  register_special_effect( 67747,   window_of_stacks_on_use ); /* (heroic) */
  register_special_effect( 67736,   window_of_stacks_on_use ); /* Talisman / Fetish of Volatile Power */
  register_special_effect( 67744,   window_of_stacks_on_use ); /* (heroic) */
  register_special_effect( 67758,   reign_of_the_unliving ); /* Reign of the Unliving (heroic) */
  /* Dislodged Foreign Object. Was "71600Trigger"/"71643Trigger", which triggers
   * the per-stack aura directly - and that aura is infinite in this client,
   * because the real 20s duration lives on 71601/71644. One permanent stack per
   * proc instead of ten stacks for twenty seconds. See item::dislodged_foreign_object. */
  register_special_effect( 71602,   item::dislodged_foreign_object   );
  register_special_effect( 71645,   item::dislodged_foreign_object   );
  register_special_effect( 309563,  item::black_bruise ); /* Black Bruise - Necrotic Touch: a 10 s buff, every melee hit */
  register_special_effect( 97138,   "97139Trigger"   ); /* Matrix Restabilizer */
  /* Blackened Naaru Sliver. Was "45041Trigger", which skips Battle Trance (45040,
   * the 20s window) and points straight at Combat Insight (45041), whose duration
   * in this client is `Aura (infinite)` - so its stacks never came off. Same bug
   * as Dislodged Foreign Object, with the stacks earned by swinging rather than
   * by a timer. See item::dislodged_foreign_object, which handles both. */
  register_special_effect( 45355,   item::dislodged_foreign_object   );
  register_special_effect( 364917,  "17499Trigger"   ); /* Malown's Slam */
  register_special_effect( 258885,  "258888Trigger"  ); /* Gahz'rilla Fang */
  register_special_effect( 107786,  nokaled          ); /* No'Kaled, the Elements of Death (normal) */
  register_special_effect( 109866,  nokaled          ); /* No'Kaled, the Elements of Death (LFR) */
  register_special_effect( 109873,  nokaled          ); /* No'Kaled, the Elements of Death (heroic) */
  register_special_effect( 222015,  item::goblet_of_nightmarish_ichor ); /* Goblet of Nightmarish Ichor (BracketSim, 7 Oct 2026) */
  register_special_effect( 443545,  item::ceaseless_swarmgland ); /* Ceaseless Swarmgland (BracketSim, 7 Oct 2026) */
  register_special_effect( 366057,  item::sepulchers_savior ); /* Sepulcher's Savior, passive (BracketSim, 7 Oct 2026) */
  register_special_effect( 366061,  item::sepulchers_savior_use ); /* Sepulcher's Savior, use (BracketSim, 7 Oct 2026) */
  register_special_effect( 344221,  "344227Trigger"  ); /* Consumptive Infusion */
  register_special_effect( 457489,  "457533Trigger"  ); /* Wings of Shattered Sorrow */
  register_special_effect( 1220488, "1219104Trigger" ); /* Darkfuse Medichopper */
  // Second batch, same rule and the same working. Eight more drivers from the
  // first list were left out because they are ALREADY registered elsewhere -
  // 34749 is deliberately UNREPRESENTABLE_TRIGGER above, and the Pantheon
  // trinkets have real handlers that decline for their own reasons - and
  // registering a second time would fight an existing decision rather than fix
  // anything.
  register_special_effect( 37447,   "37445Trigger"   ); /* Serpent-Coil Braid */
  register_special_effect( 45042,   "45044Trigger"   ); /* Shifting Naaru Sliver - Power Circle */
  register_special_effect( 71835,   "71834Trigger"   ); /* Zod's Repeating Longbow */
  register_special_effect( 71836,   "71834Trigger"   ); /* Zod's Repeating Longbow (heroic) */
  register_special_effect( 215936,  "215938Trigger"  ); /* Orb of Torment */
  register_special_effect( 234110,  "234111Trigger"  ); /* Cloak of Sweltering Flame */
  register_special_effect( 253807,  "253808Trigger"  ); /* Vest of the Void's Embrace */
  register_special_effect( 384113,  "384117Trigger"  ); /* Stormslash */
  // Third batch. Three more trigger links, and one rate.
  //
  // CHILLPIKE, and the chance-on-hit rate question. the author asked how a chance on
  // hit should be modelled when a spec that lands more hits procs far more
  // often, and pointed at wowsims. They answer it the same way this engine
  // already does: `PPMManager` in wowsims/classic sim/core/attack.go computes
  // `procChance = weaponSpeed * ppm / 60` and rolls it on every landed hit, and
  // `action_t::ppm_proc_chance` here calls `weapon->proc_chance_on_swing( PPM )`,
  // which is the identical conversion. So the rate per hit falls as the weapon
  // gets faster, and a spec landing more hits does proc more - deliberately.
  //
  // What wowsims adds is that a chance-on-hit proc's own damage carries
  // `SpellFlagSuppressWeaponProcs`, so procs cannot chain off each other.
  //
  // The RATE is theirs and is cited rather than invented, which is the part this
  // project has never had for these weapons: wowsims/classic
  // sim/common/item_effects.go:781 gives Chillpike 1.0 PPM. Spell 19260 is both
  // the driver and the damage, so no trigger is named.
  register_special_effect( 19260,   item::chillpike  ); /* Chillpike - Frost Blast, 1.0 PPM (wowsims) */
  // Fourth batch, 23 September: drivers the item register had filed "not damage"
  // on tooltip wording ("Increases attack power by", no "your"). See the handlers.
  register_special_effect( 36041,   item::heartrazor ); /* Heartrazor - 1.17 PPM own hand + main-hand poison hits (the author's logs, 14 Nov 2026) */
  register_special_effect( 23719,   item::untamed_blade ); /* The Untamed Blade - Untamed Fury, 1.0 PPM own hand (wowsims classic; the author's logs agree, 14 Nov 2026) */
  register_special_effect( 38282,   item::singing_crystal_axe ); /* Singing Crystal Axe - The Blade's Song, 1.06 PPM own hand (the author's logs, 14 Nov 2026) */
  register_special_effect( 17152,   item::destiny ); /* Destiny - 0.90 PPM own hand (the author's logs, 14 Nov 2026) */
  register_special_effect( 9806,    item::phantom_blade ); /* Phantom Blade - Phantom Strike armor debuff, 2.7 PPM (the author's log) */
  register_special_effect( 144260,  item::vibroblade ); /* Vibroblade - Puncture Armor debuff, 1.4 PPM (the author's log) */
  register_special_effect( 16928,   item::annihilator ); /* Annihilator - Armor Shatter debuff x3, 1.6 PPM (the author's log) */
  register_special_effect( 13752,   item::dazzling_longsword ); /* Dazzling Longsword - Faerie Fire armor debuff, 0.17 PPM (ranked log) */
  register_special_effect( 36111,   item::world_breaker ); /* World Breaker - 3.7/60 per hit, spent by the next attack (wowsims tbc) */
  register_special_effect( 33489,   item::blackout_truncheon ); /* Blackout Truncheon - Blinding Speed, 0.8 PPM (wowsims tbc) */
  register_special_effect( 34580,   item::despair ); /* Despair - Impale, 0.5 PPM (wowsims tbc) */
  register_special_effect( 24388,   item::lobotomizer ); /* The Lobotomizer - Brain Damage, 0.4 PPM (the author, 30 Oct 2026) */
  register_special_effect( 15712,   linkens_boomerang ); /* Linken's Boomerang 11905 - its use's damage */
  register_special_effect( 15600,   hand_of_justice ); /* Hand of Justice 11815 - 1 extra attack, 1.333% a melee hit, 2 sec cd */
  register_special_effect( 209122,  removed_artifact_use ); /* Ashbringer 137582 (quest copy) - Wake of Ashes, removed */
  register_special_effect( 209202,  removed_artifact_use ); /* Truthguard 137661 (quest copy) - Eye of Tyr, removed */
  register_special_effect( 18264,   item::headmasters_charge ); /* Headmaster's Charge - Intellect for the whole fight (the author, 1 Nov 2026) */
  // 14 Oct 2026: the rest of the Loot Finder's CHANCE_ON_HIT weapons with a rate in wowsims (see legacy_coh_spell).
  register_special_effect( 21151,  gutgore_ripper );       /* Gutgore Ripper 17071 - 1.0 PPM (wowsims classic) */
  register_special_effect( 69180,  gutgore_ripper );       /* Rusted Gutgore Ripper 49437 */
  register_special_effect( 69181,  gutgore_ripper );       /* Tarnished Gutgore Ripper 49465 */
  register_special_effect( 69211,  deathbringer_bolt );    /* Empowered Deathbringer 49297 - 1.0 PPM (Deathbringer, wowsims classic) */
  register_special_effect( 69212,  deathbringer_bolt );    /* Raging Deathbringer 49500 */
  register_special_effect( 144241, shadowstrike_drain );   /* Shadowstrike 17074 - 2.2 PPM (wowsims classic) */
  register_special_effect( 144231, shadowstrike_drain );   /* Reclaimed Shadowstrike 49302 */
  register_special_effect( 21170,  shadowstrike_drain );   /* Reinforced Shadowstrike 49496 */
  register_special_effect( 22639,  eskhandars_rake );      /* Eskhandar's Left Claw 18202 - 1.0 PPM (wowsims classic) */
  register_special_effect( 23267,  perditions_blade );     /* Perdition's Blade 18816 - 2.8 PPM (wowsims classic) */
  register_special_effect( 21140,  drake_talon_cleaver );  /* Drake Talon Cleaver 19353 - 1.0 PPM (wowsims classic) */
  register_special_effect( 26415,  kalimdors_revenge );    /* Kalimdor's Revenge 21679 - 1.25 PPM (wowsims classic) */
  register_special_effect( 34696,  glaive_of_the_pit );    /* Glaive of the Pit 28774 - 3.7/60 a hit (wowsims tbc) */
  register_special_effect( 35131,  the_bladefist );        /* The Bladefist 29348 - 2.7/60 a hit (wowsims tbc) */
  register_special_effect( 36070,  rod_of_the_sun_king );  /* Rod of the Sun King 29996 - 2.7/60 a hit (wowsims tbc) */
  register_special_effect( 40291,  syphon_of_the_nathrezim ); /* Syphon of the Nathrezim 32262 - 1.0 PPM (wowsims tbc) */
  // 31 Oct 2026: forty-one old CHANCE_ON_HIT weapons outside the Loot Finder, wowsims rates (see LEGACY_COH_1031).
  register_special_effect( 10373 , legacy_coh_1031 ); /* Pendulum of Doom */
  register_special_effect( 144250, legacy_coh_1031 ); /* Nightblade */
  register_special_effect( 18107 , legacy_coh_1031 ); /* Gut Ripper */
  register_special_effect( 18289 , legacy_coh_1031 ); /* Gravestone War Axe */
  register_special_effect( 18633 , legacy_coh_1031 ); /* Frightskull Shaft */
  register_special_effect( 18652 , legacy_coh_1031 ); /* Barovian Family Sword */
  register_special_effect( 18656 , legacy_coh_1031 ); /* Ebon Hilt of Marduk */
  register_special_effect( 13519 , legacy_coh_1031 ); /* Shortsword of Vengeance */
  register_special_effect( 13486 , legacy_coh_1031 ); /* Bloodletter Scalpel */
  register_special_effect( 144248, legacy_coh_1031 ); /* Serpent Slicer */
  register_special_effect( 17504 , legacy_coh_1031 ); /* Bloodrazor */
  register_special_effect( 20883 , legacy_coh_1031 ); /* Joonho's Mercy */
  register_special_effect( 13439 , legacy_coh_1031 ); /* Hammer of the Northern Wind (and Winter's Bite: nothing) */
  register_special_effect( 144246, legacy_coh_1031 ); /* Shadowblade */
  register_special_effect( 144244, legacy_coh_1031 ); /* Hanzo Sword */
  register_special_effect( 16405 , legacy_coh_1031 ); /* Vilerend Slicer, The Needler */
  register_special_effect( 16454 , legacy_coh_1031 ); /* Searing Needle */
  register_special_effect( 16898 , legacy_coh_1031 ); /* Blazing Rapier */
  register_special_effect( 18082 , legacy_coh_1031 ); /* Volcanic Hammer */
  register_special_effect( 13318 , legacy_coh_1031 ); /* Blood Talon */
  register_special_effect( 13442 , legacy_coh_1031 ); /* Baron Charr's Sceptre */
  register_special_effect( 16921 , legacy_coh_1031 ); /* Masterwork Stormhammer */
  register_special_effect( 18833 , legacy_coh_1031 ); /* Alcor's Sunrazor */
  register_special_effect( 144240, legacy_coh_1031 ); /* Thunderstrike (and Reclaimed Thunderstrike: nothing) */
  register_special_effect( 18086 , legacy_coh_1031 ); /* Teebu's Blazing Longsword (and the Scorching remake: nothing) */
  register_special_effect( 18398 , legacy_coh_1031 ); /* Glacial Blade */
  register_special_effect( 23592 , legacy_coh_1031 ); /* Electrified Dagger */
  register_special_effect( 24251 , legacy_coh_1031 ); /* Zulian Slicer (and Gurubashi Slicer: nothing) */
  register_special_effect( 24257 , legacy_coh_1031 ); /* Jeklik's Crusher (and Gurubashi Crusher: nothing) */
  register_special_effect( 24993 , legacy_coh_1031 ); /* Emerald Dragonfang */
  register_special_effect( 29155 , legacy_coh_1031 ); /* Corrupted Ashbringer */
  register_special_effect( 26693 , legacy_coh_1031 ); /* Neretzek, The Blood Drinker */
  register_special_effect( 24585 , legacy_coh_1031 ); /* Blade of Unquenched Thirst */
  register_special_effect( 144238, legacy_coh_1031 ); /* Empyrean Demolisher */
  register_special_effect( 144239, legacy_coh_1031 ); /* Arcanite Champion */
  register_special_effect( 16916 , legacy_coh_1031 ); /* Khorium Champion */
  register_special_effect( 144232, legacy_coh_1031 ); /* Lionheart Champion */
  register_special_effect( 34513 , legacy_coh_1031 ); /* Lionheart Executioner */
  register_special_effect( 21165 , legacy_coh_1031 ); /* Dragonstrike */
  register_special_effect( 12686 , legacy_coh_1031 ); /* Ragehammer */
  // 1 Nov 2026: fifty more, Iron Knuckles's driver included (LEGACY_COH_1101 note above LEGACY_COH_1031).
  register_special_effect( 20869 , legacy_coh_1031 ); /* Glacial Stone */
  register_special_effect( 144272, legacy_coh_1031 ); /* Tranquillien Flamberge, Ghoulfang */
  register_special_effect( 18077 , legacy_coh_1031 ); /* Venom Web Fang */
  register_special_effect( 18092 , legacy_coh_1031 ); /* Shiver Blade */
  register_special_effect( 18217 , legacy_coh_1031 ); /* Duskbringer */
  register_special_effect( 144271, legacy_coh_1031 ); /* Black Malice */
  register_special_effect( 18197 , legacy_coh_1031 ); /* Serpent's Kiss */
  register_special_effect( 13480 , legacy_coh_1031 ); /* Night Reaver */
  register_special_effect( 144268, legacy_coh_1031 ); /* Shadowfang, Skeletal Club */
  register_special_effect( 16413 , legacy_coh_1031 ); /* Searing Blade */
  register_special_effect( 13491 , legacy_coh_1031 ); /* Iron Knuckles */
  register_special_effect( 13518 , legacy_coh_1031 ); /* Blackvenom Blade */
  register_special_effect( 16400 , legacy_coh_1031 ); /* Naraxis' Fang */
  register_special_effect( 144265, legacy_coh_1031 ); /* Wyvern Tailspike */
  register_special_effect( 144264, legacy_coh_1031 ); /* Killmaim */
  register_special_effect( 17510 , legacy_coh_1031 ); /* Sword of Corruption */
  register_special_effect( 13527 , legacy_coh_1031 ); /* Supercharger Battle Axe */
  register_special_effect( 144263, legacy_coh_1031 ); /* Bloodpike */
  register_special_effect( 18199 , legacy_coh_1031 ); /* Burning War Axe */
  register_special_effect( 18200 , legacy_coh_1031 ); /* Bloodspiller */
  register_special_effect( 14106 , legacy_coh_1031 ); /* The Black Knight */
  register_special_effect( 16401 , legacy_coh_1031 ); /* Poison-Tipped Bone Spear */
  register_special_effect( 18204 , legacy_coh_1031 ); /* Cobalt Crusher */
  register_special_effect( 13530 , legacy_coh_1031 ); /* Tainted Pierce */
  register_special_effect( 144258, legacy_coh_1031 ); /* Midnight Axe */
  register_special_effect( 18208 , legacy_coh_1031 ); /* Scorpion Sting */
  register_special_effect( 144254, legacy_coh_1031 ); /* Sliverblade */
  register_special_effect( 16407 , legacy_coh_1031 ); /* Edge of Winter */
  register_special_effect( 144251, legacy_coh_1031 ); /* Frost Tiger Blade */
  register_special_effect( 13438 , legacy_coh_1031 ); /* Excavator's Brand */
  register_special_effect( 14126 , legacy_coh_1031 ); /* Grim Reaper */
  register_special_effect( 18214 , legacy_coh_1031 ); /* Witchfury */
  register_special_effect( 16415 , legacy_coh_1031 ); /* Taran Icebreaker */
  register_special_effect( 9796  , legacy_coh_1031 ); /* Blight */
  register_special_effect( 16411 , legacy_coh_1031 ); /* Deathblow */
  register_special_effect( 18104 , legacy_coh_1031 ); /* Axe of the Deep Woods */
  register_special_effect( 17148 , legacy_coh_1031 ); /* Brain Hacker */
  register_special_effect( 16603 , legacy_coh_1031 ); /* Demonfork */
  register_special_effect( 17407 , legacy_coh_1031 ); /* The Blackrock Slicer */
  register_special_effect( 144237, legacy_coh_1031 ); /* Ancient Hakkari Manslayer */
  register_special_effect( 24254 , legacy_coh_1031 ); /* Sceptre of Smiting, Sceptre of Hexing */
  register_special_effect( 18205 , legacy_coh_1031 ); /* Arlokk's Grasp, Gurubashi's Grasp */
  register_special_effect( 144230, legacy_coh_1031 ); /* Reclaimed Thunderstrike */
  register_special_effect( 250765, ampoule_of_pure_void );    /* Ampoule of Pure Void 151312 - use: 10 sec Shadow pool */
  register_special_effect( 96887,   item::variable_pulse_lightning_capacitor ); /* VPLC - wowsims cata */
  register_special_effect( 37657,   the_lightning_capacitor ); /* The Lightning Capacitor 28785 - 3 crit charges, Lightning Bolt */
  register_special_effect( 37507,   talon_of_alar ); /* Talon of Al'ar 30448 - Arcane Shot -> Shot Power */
  // 5 Nov 2026: items outside the Loot Finder that reuse a handler above.
  register_special_effect( 54841,   thunder_capacitor ); /* Thunder Capacitor 38072 - crit charges, Lightning Bolt 54843 */
  register_special_effect( 348249,  item::tiny_abomination_in_a_jar ); /* Minuscule Abomination in a Jar 183650 (Timewalking) */
  register_special_effect( 18138,   deathbringer_bolt ); /* Deathbringer 17068 (on-equip row) - 1.0 PPM, wowsims classic */
  register_special_effect( 21179,   legacy_coh_1031 ); /* Reinforced Thunderstrike 49497 */
  register_special_effect( 59043,   dusk_blade ); /* The Dusk Blade 43613 - Night Blade rate (assumed) */
  register_special_effect( 95678,   twilight_blade ); /* The Twilight Blade 68163 */
  register_special_effect( 127890,  gloaming_blade ); /* The Gloaming Blade 88149 */
  register_special_effect( 1224456, cut_of_the_curseblade ); /* Nightfall weapons 237775 etc. */
  register_special_effect( 308913,  tome_fiery_arcana ); /* Tome of Fiery Arcana 172132 */
  register_special_effect( 308912,  tome_ice_lord ); /* Tome of the Ice Lord 172131 */
  register_special_effect( 308914,  tome_shadow_force ); /* Tome of Shadow Force 172130 */
  register_special_effect( 308915,  tome_arcane ); /* Tome of Arcane Domination 172129 */
  register_special_effect( 202911,  wrath_of_elune ); /* Vibrant Temple Masonry 121649 */
  register_special_effect( 202916,  wrath_of_elune ); /* Temple Priestess' Charm 121647 */
  register_special_effect( 224158,  pocket_void_portal ); /* Pocket Void Portal 121810 */
  register_special_effect( 224153,  nether_conductors ); /* Nether Conductors 121808 */
  register_special_effect( 202840,  stellagosas_breath ); /* Stellagosa's Breath 132964 */
  register_special_effect( 256067,  lightning_tether ); /* Lightning Tether 158681 */
  register_special_effect( 391525,  beogokas_tooth_and_claw ); /* Beogoka's Tooth and Claw 200673 */
  register_special_effect( 387459,  versatile_storm_lure ); /* Versatile Storm Lure 199555 */
  register_special_effect( 1307781, sharp_axe_holster ); /* Sharp Axe Holster 280123 */
  register_special_effect( 1273106, lucky_lynx_locket ); /* Lucky Lynx Locket 265027 */
  register_special_effect( 389082,  tempest_arc ); /* Tempest Arc 200139 */
  register_special_effect( 442701,  vengeful_fire_spirit ); /* Vengeful Fire Spirit 219014 */
  register_special_effect( 1260244, fetid_dartfrog_idol ); /* Fetid Dartfrog Idol 256326 */
  register_special_effect( 392008,  gruffys_dented_horn ); /* Gruffy's Dented Horn 200755 */
  register_special_effect( 389302,  memory_of_nulltheria ); /* Memory of Nulltheria 200236 */
  register_special_effect( 392090,  unstable_arcane_cell ); /* Unstable Arcane Cell 200760 */
  register_special_effect( 384580,  crude_wind_charm ); /* Crude Wind Charm 198432 */
  register_special_effect( 224169,  huntmasters_injector ); /* Huntmaster's Injector 140533 */
  register_special_effect( 224164,  mountain_rage_shaker ); /* Mountain Rage Shaker 121806 */
  register_special_effect( 231943,  fluctuating_arc_capacitor ); /* Fluctuating Arc Capacitor 140035 */
  // 5 Nov 2026, batch 2: the next ~45 items outside the Loot Finder (see item_spell_stats above for the list left out).
  register_special_effect( 310362,  purified_corruption );        /* Corrupted Rings 174050-174057: Purified */
  register_special_effect( 378315,  savage_inspiration );         /* Savage Bow 193495 */
  register_special_effect( 26596,   item_weapon_damage );         /* Bronze Band of Force 30804 */
  register_special_effect( 25901,   item_weapon_damage );         /* Might of Cenarius 21189 */
  register_special_effect( 26598,   item_weapon_damage );         /* Opal Necklace of Impact 21766 */
  register_special_effect( 33488,   item_weapon_damage );         /* Braided Eternium Chain 24114 */
  register_special_effect( 331993,  call_of_the_shadows );        /* Nathrezim Acolyte's Band 180349 */
  register_special_effect( 308911,  therazanes_touch );           /* Therazane's Touch 172134 */
  register_special_effect( 28142,   power_of_the_guardian );      /* Atiesh 22589 */
  register_special_effect( 28143,   power_of_the_guardian );      /* Atiesh 22630 */
  register_special_effect( 28144,   power_of_the_guardian );      /* Atiesh 22631 */
  register_special_effect( 28145,   power_of_the_guardian );      /* Atiesh 22632 */
  register_special_effect( 25207,   jewelcrafted_party_buff );    /* Amulet of the Moon 20830 */
  register_special_effect( 25211,   jewelcrafted_party_buff );    /* Heavy Golden Necklace of Battle 20831 */
  register_special_effect( 25607,   jewelcrafted_party_buff );    /* Jade Pendant of Blasting 20966 */
  register_special_effect( 31033,   jewelcrafted_party_buff );    /* Eye of the Night 24116 */
  register_special_effect( 31026,   jewelcrafted_party_buff );    /* Embrace of the Dawn 24117 */
  register_special_effect( 31035,   jewelcrafted_party_buff );    /* Chain of the Twilight Owl 24121 */
  register_special_effect( 31025,   jewelcrafted_party_buff );    /* Braided Eternium Chain 24114 */
  register_special_effect( 56184,   twilight_serpent );           /* Figurine - Twilight Serpent 42395 */
  register_special_effect( 428791,  gigantifier );                /* Gigantifier 211346 */
  register_special_effect( 428803,  knick_of_time );              /* Knick of Time 211345 */
  register_special_effect( 127793,  alerages_reserve_keg );       /* Alerage's Reserve Keg 88369 */
  register_special_effect( 408915,  magma_serpent_lure );         /* Magma Serpent Lure 205229 */
  register_special_effect( 445165,  arathi_demolition_charge );   /* Arathi Demolition Charge 220118 */
  register_special_effect( 1214941, blastmaster3000 );            /* Blastmaster3000 234717 */
  register_special_effect( 406459,  friendship_censer );          /* Friendship Censer 204728 */
  register_special_effect( 1297145, spirit_rending_poison );      /* Spirit-Rending Poison 274497 */
  register_special_effect( 308776,  brain_damage_308776 );        /* The Lobotomizer 172137 */
  register_special_effect( 1283380, puzzling_crypt_relic );       /* Puzzling Crypt Relic 252677 */
  register_special_effect( 408609,  volatile_crystal_shard );     /* Volatile Crystal Shard 205192 */
  register_special_effect( 408631,  drakeforged_magma_charm );    /* Drakeforged Magma Charm 205195 */
  register_special_effect( 449541,  deephunters_bloody_hook );    /* Deephunter's Bloody Hook 221233 */
  register_special_effect( 1216398, bashful_book );               /* Bashful Book 235283 */
  register_special_effect( 406743,  suspended_sulfuric_droplet ); /* Suspended Sulfuric Droplet 204805 */
  register_special_effect( 376801,  ekrazathals_colored_fang );   /* Ekrazathal's Colored Fang 194333 */
  register_special_effect( 328603,  glowing_endmire_stinger );    /* Glowing Endmire Stinger 179927 */
  register_special_effect( 444410,  blade_of_hatred );            /* Blade of Hatred 219919 / 219923 */
  register_special_effect( 54695,   death_knights_anguish );      /* Death Knight's Anguish 38212 */
  register_special_effect( 96924,   apparatus_titanic_power );    /* Apparatus of Khaz'goroth 68972 / 69113 */
  register_special_effect( 96934,   apparatus_blessing );         /* Apparatus of Khaz'goroth: the use */
  register_special_effect( 24658,   zandalarian_hero_charm );     /* Zandalarian Hero Charm 19950 */
  register_special_effect( 24661,   zandalarian_hero_medallion ); /* Zandalarian Hero Medallion 19949 */
  register_special_effect( 40442,   ashtongue_equilibrium );      /* Ashtongue Talisman of Equilibrium 32486 */
  register_special_effect( 40438,   ashtongue_acumen );           /* Ashtongue Talisman of Acumen 32490 */
  register_special_effect( 40463,   ashtongue_vision );           /* Ashtongue Talisman of Vision 32491 */
  register_special_effect( 40470,   ashtongue_zeal );             /* Ashtongue Talisman of Zeal 32489 */
  register_special_effect( 132586,  pvp_weapon_budget );          /* the 105 Mists of Pandaria Gladiator's two-handers */
  register_special_effect( 1283377, fragmented_light_shard );     /* Fragmented Light Shard 251882 */
  register_special_effect( 187614,  thorasus );                   /* Thorasus, the Stone Heart of Draenor 124634 */
  register_special_effect( 187615,  maalus );                     /* Maalus, the Blood Drinker 124636 */
  register_special_effect( 187611,  nithramus );                  /* Nithramus, the All-Seer 124635 */
  register_special_effect( 187613,  sanctus );                    /* Sanctus, Sigil of the Unbroken 124637 */
  // 6 Nov 2026: channelled items, pressed only by a line that names them (see bs_item_channel_t).
  register_special_effect( 390458,  torrent_callers_shell );      /* Torrent Caller's Shell 200552 */
  register_special_effect( 336866,  brimming_ember_shard );       /* Brimming Ember Shard 175733, 181360 */
  register_special_effect( 13183,   goblin_dragon_gun );          /* Goblin Dragon Gun 10727 */
  register_special_effect( 222634,  hargals_bladestorm );         /* Hargal's Favorite Trinket 140161 */
  // Batch 3 (6 Nov 2026): items whose spell is missing from the client data (hand-built from the tooltips).
  register_special_effect( 10578,   bs_helm_of_fire );              /* Helm of Fire 8348 */
  register_special_effect( 18364,   bs_cloak_of_fire );             /* Cloak of Fire 14134 */
  register_special_effect( 59197,   bs_fire_eaters_guide );         /* Fire Eater's Guide 43660 */
  register_special_effect( 59199,   bs_stormbound_tome );           /* Stormbound Tome 43663 */
  register_special_effect( 60060,   bs_manual_of_clouds );          /* Manual of Clouds 43664 */
  register_special_effect( 59191,   bs_tome_of_kings );             /* Tome of Kings 43656 */
  register_special_effect( 144300,  bs_bulwark_of_kings );          /* Bulwark of Kings 28484 */
  register_special_effect( 18787,   bs_cloudkeeper_legplates );     /* Cloudkeeper Legplates 14554 */
  register_special_effect( 32980,   bs_circlet_of_arcane_might );   /* Circlet of Arcane Might 24123 */
  register_special_effect( 34598,   bs_robe_of_the_elder_scribes ); /* Robe of the Elder Scribes 28602 */
  register_special_effect( 9233,    bs_red_whelp_gloves );          /* Red Whelp Gloves 7284 */
  register_special_effect( 7721,    bs_fiery_plate_gauntlets );     /* Fiery Plate Gauntlets 12631 */
  register_special_effect( 16615,   bs_storm_gauntlets );           /* Storm Gauntlets 12632 */
  register_special_effect( 13959,   bs_grand_marshals_aegis );      /* Grand Marshal's Aegis 18825 + replicas */
  register_special_effect( 7619,    bs_vile_protector );            /* Vile Protector 7747 */
  register_special_effect( 7617,    bs_totem_of_infliction );       /* Totem of Infliction 1131 */
  register_special_effect( 144320,  bs_girdle_of_reprisal );        /* Girdle of Reprisal 11861 */
  register_special_effect( 18815,   bs_skullflame_drain );          /* Skullflame Shield 1168 */
  register_special_effect( 18816,   bs_skullflame_fire );           /* Skullflame Shield 1168 */
  register_special_effect( 51414,   bs_venomous_tome );             /* Venomous Tome 38579 */
  register_special_effect( 144317,  bs_cloak_of_flames );           /* Cloak of Flames 3475 */
  register_special_effect( 16550,   bs_bonespike_shoulder );        /* Bonespike Shoulder 12588 */
  register_special_effect( 27043,   bs_beastmasters_gloves );       /* Beastmaster's Gloves 22015 */
  register_special_effect( 27206,   bs_beastmasters_boots );        /* Beastmaster's Boots 22061 */
  register_special_effect( 23300,   bs_judgment_gloves<3, 4315, 22> );  /* Paladin PvP gloves: +Holy damage to Judgment */
  register_special_effect( 144306,  bs_judgment_gloves<4, 8630, 22> );
  register_special_effect( 144307,  bs_judgment_gloves<3, 4495, 35> );
  register_special_effect( 144308,  bs_judgment_gloves<4, 9365, 27> );
  register_special_effect( 144309,  bs_judgment_gloves<2, 5640, 22> );
  register_special_effect( 144310,  bs_judgment_gloves<4, 4830, 35> );
  register_special_effect( 33020,   bs_lightning_shield_gloves );   /* Shaman PvP gloves: +8% Lightning Shield */
  register_special_effect( 17447,   bs_no_effect );   /* Circle of Flame (health to mana, self channel) */
  register_special_effect( 470626,  bs_circle_of_flame );   /* Circle of Flame: health -> mana channel, manual only */
  register_special_effect( 65010,   bs_spark_of_hope );     /* Spark of Hope: base mana cost - N */
  register_special_effect( 97119,   item::variable_pulse_lightning_capacitor ); /* VPLC (heroic) - wowsims cata */
  register_special_effect( 469933,  item::molten_ironfoe ); /* Molten Ironfoe - Molten Strike */
  register_special_effect( 259006,  "259014Trigger"  ); /* Venomstrike - Venom Shot */
  register_special_effect( 29633,   "29644Trigger"   ); /* Galgann's Fireblaster - Fire Blast */
  register_special_effect( 470629,  item::houndmasters_weapons ); /* Magma-Shot Boomstick, Houndmaster's Bow - beasts only */
  register_special_effect( 13533,  item::jackhammer                      );
  register_special_effect( 22640,  item::eskhandars_right_claw           );
  register_special_effect( 21992,  item::thunderfury                     );
  register_special_effect( 71903,  item::shadowmourne                    );
  register_special_effect( 71845,  item::nibelung                        );
  register_special_effect( 101056, item::dragonwrath                     ); /* Dragonwrath, Tarecgosa's Rest */
  register_special_effect( 71846,  item::nibelung                        );
  // Souldrinker, all three Dragon Soul difficulties. The drivers are hollow in
  // this client; the share of max health is keyed off the ITEM id instead.
  register_special_effect( 107895, item::souldrinker                     );  // Normal  77193
  register_special_effect( 109832, item::souldrinker                     );  // Heroic  78479
  register_special_effect( 109829, item::souldrinker                     );  // LFR     78488
  /*
   * The drivers the GAME casts, seen by name in the author's combat log on 19
   * September 2026. They are wowsims' ids, not the ones this client's
   * item_effect.inc carries, and both sets are registered because registering a
   * driver that never fires costs nothing and missing one costs the effect.
   */
  register_special_effect( 108022, item::souldrinker                     );  // cast in game, Normal
  register_special_effect( 109831, item::souldrinker                     );  // cast in game, Heroic
  register_special_effect( 109828, item::souldrinker                     );  // cast in game, LFR
  // Gurthalak: the summon is modelled, the tentacle's damage is zero until a log
  // gives a post-squish figure. See the note above namespace gurthalak.
  register_special_effect( 107810, item::gurthalak                       );  // 77191
  register_special_effect( 109841, item::gurthalak                       );  // 78478
  register_special_effect( 109839, item::gurthalak                       );  // 78487
  register_special_effect( 21153,  item::bonereavers_edge                );
  register_special_effect( 34774,  item::dragonspine_trophy              ); /* Dragonspine Trophy */
  register_special_effect( 29601,  item::stack_per_cast_use              ); /* Pendant of the Violet Eye */
  register_special_effect( 64999,  item::stack_per_cast_use              ); /* Meteorite Crystal */
  register_special_effect( 23720,  item::blessing_of_the_black_book      ); /* The Black Book 19337 - pet attack power */
  register_special_effect( 21162,  item::sulfuras                        ); /* Sulfuras, Hand of Ragnaros */
  register_special_effect( 34584,  item::love_struck                     ); /* Masquerade Gown (no client data) */
  register_special_effect( 71406,  item::tiny_abomination_in_a_jar       );
  register_special_effect( 71545,  item::tiny_abomination_in_a_jar       );
  // 71892 (Heartpierce Heroic, 50641) is NOT registered: its proc does not fire in the live game (seen in game, 21 Sep 2026;
  // only the 25 Normal copy procs), so the Heroic dagger sims as stats only.
  register_special_effect( 71880,  item::heartpierce                    );
  register_special_effect( 38307,  item::night_blade                    ); /* The Night Blade - item.cpp is_restored_chance_on_hit */
  register_special_effect( 71838,  item::bryntroll                      ); /* Bryntroll, the Bone Arbiter */
  register_special_effect( 71839,  item::bryntroll                      ); /* Bryntroll, the Bone Arbiter (heroic) */
  register_special_effect( 72413,  "10%"                                ); /* ICC Melee Ring */
  register_special_effect( 96976,  item::matrix_restabilizer            ); /* Matrix Restabilizer */
  register_special_effect( 107824, "1Tick_108016Trigger_20Dur"          ); /* Kiril, Fury of Beasts */
  register_special_effect( 109862, "1Tick_109860Trigger_20Dur"          ); /* Kiril, Fury of Beasts */
  register_special_effect( 109865, "1Tick_109863Trigger_20Dur"          ); /* Kiril, Fury of Beasts */
  register_special_effect( 107995, item::vial_of_shadows                );
  register_special_effect( 109725, item::vial_of_shadows                );
  register_special_effect( 109722, item::vial_of_shadows                );
  register_special_effect( 108006, item::cunning_of_the_cruel           );
  register_special_effect( 109799, item::cunning_of_the_cruel           );
  register_special_effect( 109801, item::cunning_of_the_cruel           );
  register_special_effect( 243988, item::blazefury_medallion            ); /* Kazzak Neck */

  /* Misc effects */
  register_special_effect( 188534, item::felmouth_frenzy                );

  /* Warlords of Draenor 6.2 */
  register_special_effect( 184270, item::mirror_of_the_blademaster      );
  register_special_effect( 184291, item::soul_capacitor                 );
  // Hellfire Citadel class trinkets, one passive per spec (13 Nov 2026) - see hfc_modifiers.
  register_special_effect( 184897, hfc_modifiers ); /* HFC class trinket: Unholy Coil (Reaper's Harvest, Blood) */
  register_special_effect( 184877, hfc_modifiers ); /* HFC class trinket: Wildcat Celerity (Seed of Creation, Feral) */
  register_special_effect( 184900, hfc_modifiers ); /* HFC class trinket: Beastlord (Talisman of the Master Tracker, BM) */
  register_special_effect( 184902, hfc_modifiers ); /* HFC class trinket: Blackness (Talisman of the Master Tracker, Survival) */
  register_special_effect( 184917, hfc_modifiers ); /* HFC class trinket: Eviscerating Blade (Bleeding Hollow Toxin Vessel, Outlaw) */
  register_special_effect( 184918, hfc_modifiers ); /* HFC class trinket: From the Shadows (Bleeding Hollow Toxin Vessel, Subtlety) */
  register_special_effect( 184919, hfc_modifiers ); /* HFC class trinket: Elemental Bellows (Core of the Primal Elements, Elemental) */
  register_special_effect( 184920, hfc_modifiers ); /* HFC class trinket: Furious Winds (Core of the Primal Elements, Enhancement) */
  register_special_effect( 184922, hfc_modifiers ); /* HFC class trinket: Epidemic (Fragment of the Dark Star, Affliction) */
  register_special_effect( 184898, hfc_frozen_obliteration ); /* HFC class trinket: Frozen Obliteration (Reaper's Harvest, Frost) */
  register_special_effect( 184983, hfc_wandering_plague ); /* HFC class trinket: Wandering Plague (Reaper's Harvest, Unholy) */
  register_special_effect( 184904, hfc_pyrosurge ); /* HFC class trinket: Pyrosurge (Tome of Shifting Words, Fire) */
  register_special_effect( 184905, hfc_shatterlance ); /* HFC class trinket: Shatterlance (Tome of Shifting Words, Frost) */
  register_special_effect( 184908, hfc_furious_sun ); /* HFC class trinket: Furious Sun (Sacred Draenic Incense, Windwalker) */
  register_special_effect( 184911, hfc_focus_of_vengeance ); /* HFC class trinket: Focus of Vengeance (Libram of Vindication, Retribution) */
  register_special_effect( 184915, hfc_mental_fatigue ); /* HFC class trinket: Mental Fatigue (Repudiation of War, Shadow) */
  register_special_effect( 184916, hfc_toxic_mutilator ); /* HFC class trinket: Toxic Mutilator (Bleeding Hollow Toxin Vessel, Assassination) */
  register_special_effect( 184924, hfc_flamelicked ); /* HFC class trinket: Flamelicked (Fragment of the Dark Star, Destruction) */
  register_special_effect( 184925, hfc_tactical_surge ); /* HFC class trinket: Tactical Surge (Worldbreaker's Resolve, Arms) */
  register_special_effect( 184926, hfc_berserkers_fury ); /* HFC class trinket: Berserker's Fury (Worldbreaker's Resolve, Fury) */
  register_special_effect( 183942, item::insatiable_hunger              );
  register_special_effect( 184066, item::prophecy_of_fear               );
  register_special_effect( 183951, item::unblinking_gaze_of_sethe       );
  register_special_effect( 184249, item::discordant_chorus              );
  register_special_effect( 184257, item::empty_drinking_horn            );
  register_special_effect( 184767, item::tyrants_decree                 );
  register_special_effect( 184762, item::warlords_unseeing_eye          );
  register_special_effect( 201404, item::gronntooth_war_horn            );
  register_special_effect( 201407, item::infallible_tracking_charm      );
  register_special_effect( 201409, item::orb_of_voidsight               );
  register_special_effect( 429257, item::witherbarks_branch             );

  /* Warlords of Draenor 6.0 */
  register_special_effect( 177085, item::blackiron_micro_crucible       );
  register_special_effect( 177071, item::humming_blackiron_trigger      );
  register_special_effect( 177104, item::battering_talisman_trigger     );
  register_special_effect( 177098, item::forgemasters_insignia          );
  register_special_effect( 177090, item::autorepairing_autoclave        );
  register_special_effect( 177171, item::spellbound_runic_band          );
  register_special_effect( 177163, item::spellbound_solium_band         );

  /* Mists of Pandaria: 5.4 */
  register_special_effect( 146195, item::flurry_of_xuen                 );
  register_special_effect( 146197, item::essence_of_yulon               );

  register_special_effect( 146219, "ProcOn/Hit"                         ); /* Yu'lon's Bite */
  register_special_effect( 146251, "ProcOn/Hit"                         ); /* Thok's Tail Tip (Str proc) */

  register_special_effect( 145955, item::readiness                      );
  register_special_effect( 146019, item::readiness                      );
  register_special_effect( 146025, item::readiness                      );
  register_special_effect( 146051, item::amplification, false, true     );
  register_special_effect( 146136, item::cleave                         );

  register_special_effect( 146183, item::black_blood_of_yshaarj         );
  register_special_effect( 146286, item::skeers_bloodsoaked_talisman    );
  register_special_effect( 146315, item::prismatic_prison_of_pride      );
  register_special_effect( 146047, item::purified_bindings_of_immerseus );
  register_special_effect( 146251, item::thoks_tail_tip                 );

  /* Mists of Pandaria: 5.2 */
  // Rune of Re-Origination (139116) and Unerring Vision of Lei Shen (138964): their procs NEVER fire in the live game
  // (the author, 13 Nov 2026: "the MOP trinkets listed from throne of thunder they never proc anymore sadly") - they sim as
  // stats only. The handlers item::rune_of_reorigination / unerring_vision_of_leishen are kept for if that ever changes.
  register_special_effect( 139116, bs_no_effect                          );
  register_special_effect( 138957, item::spark_of_zandalar              );
  register_special_effect( 138964, bs_no_effect                          );

  register_special_effect( 138728, "Reverse"                            ); /* Steadfast Talisman of the Shado-Pan Assault */
  register_special_effect( 138701, "ProcOn/Hit"                         ); /* Brutal Talisman of the Shado-Pan Assault */
  register_special_effect( 138700, "ProcOn/Hit"                         ); /* Vicious Talisman of the Shado-Pan Assault */
  register_special_effect( 139171, "ProcOn/Crit_RPPMAttackCrit"         ); /* Gaze of the Twins */
  register_special_effect( 138757, "1Tick_138737Trigger"                ); /* Renataki's Soul Charm */
  register_special_effect( 138790, "ProcOn/Hit_1Tick_138788Trigger"     ); /* Wushoolay's Final Choice */
  register_special_effect( 138758, "1Tick_138760Trigger"                ); /* Fabled Feather of Ji-Kun */
  register_special_effect( 139134, "ProcOn/Crit_RPPMSpellCrit"          ); /* Cha-Ye's Essence of Brilliance */

  register_special_effect( 138865, "ProcOn/Dodge"                       ); /* Delicate Vial of the Sanguinaire */

  /* Mists of Pandaria: 5.0 */
  register_special_effect( 126650, "ProcOn/Hit"                         ); /* Terror in the Mists */
  register_special_effect( 126658, "ProcOn/Hit"                         ); /* Darkmist Vortex */

  /* Mists of Pandaria: Dungeon */
  register_special_effect( 126473, "ProcOn/Hit"                         ); /* Vision of the Predator */
  register_special_effect( 126516, "ProcOn/Hit"                         ); /* Carbonic Carbuncle */
  register_special_effect( 126482, "ProcOn/Hit"                         ); /* Windswept Pages */
  register_special_effect( 126490, "ProcOn/Crit"                        ); /* Searing Words */

  /* Mists of Pandaria: Player versus Player */
  register_special_effect( 126706, "ProcOn/Hit"                         ); /* Gladiator's Insignia of Dominance */

  /* Mists of Pandaria: Darkmoon Faire */
  register_special_effect( 128990, "ProcOn/Hit"                         ); /* Relic of Yu'lon */
  register_special_effect( 128445, "ProcOn/Crit"                        ); /* Relic of Xuen (agi) */

  /* Timewalking */
  register_special_effect( 96963, item::necromantic_focus               ); // Firelands Timewalking Trinket
  register_special_effect( 91003, item::sorrowsong                      ); // Lost City of Tol'vir Timewalking Trinket

  /**
   * Enchants
   */
  register_special_effect( { 44797, 55275, 55344 }, enchants::meta_gem_effect, false, true );
  register_special_effect( 137592, sinister_primal_diamond ); /* Sinister Primal Diamond - Tempus Repit (tempus1208) */
  register_special_effect( 137595, capacitive_primal_diamond ); /* Capacitive Primal Diamond - Lightning Strike (tempus1208) */

  /* The Burning Crusade */
  register_special_effect(  28093, "1PPM"                               ); /* Mongoose */
  // 15 Oct 2026: old weapon enchants whose driver lost its proc rate in this client ("No RPPM / PPM / Proc chance" -
  // they never fired). Rates from wowsims: classic enchant_effects.go (Fiery Weapon 6.0, Lifestealing 6.66), wotlk
  // enchant_effects.go (Icebreaker 4.0). Icy Chill (20005) and Unholy Weapon (20006) have no published rate - left out.
  // Checked against raid logs: procs per hit (abilities included) 0.27 Lifestealing, 0.25 Fiery Weapon - as these rates give.
  register_special_effect(  13897, "6PPM"                               ); /* Fiery Weapon */
  register_special_effect(  20004, "6.66PPM"                            ); /* Lifestealing */
  register_special_effect(  44525, "4PPM"                               ); /* Icebreaker */
  // 15 Oct 2026: helpers measured from raid logs (log_pet in this file).
  register_special_effect( 250093, dragons_call );         /* Dragon's Call 10847 */
  register_special_effect( 250092, book_of_the_dead );     /* Book of the Dead 13353 */
  register_special_effect( 282131, vanquished_clutches );  /* Vanquished Clutches of Yogg-Saron 46312 */
  register_special_effect( 64981, vanquished_clutches );   /* Vanquished Clutches of Yogg-Saron 156458 (same spell, same tentacle) */

  /* Wrath of the Lich King */
  register_special_effect(  59620, "1PPM"                               ); /* Berserking */
  register_special_effect(  20007, enchants::crusader                   );
  register_special_effect(  42976, enchants::executioner                );

  /* Cataclysm */
  register_special_effect(  94747, enchants::hurricane_spell            );
  register_special_effect(  74221, "1PPM"                               ); /* Hurricane Weapon */
  register_special_effect(  74245, "1PPM"                               ); /* Landslide (rogue poison rolls: sc_rogue.cpp; Demon Hunter: item::landslide_dh) */

  /* Mists of Pandaria */
  register_special_effect( 118333, enchants::dancing_steel              );
  register_special_effect( 142531, enchants::dancing_steel              ); /* Bloody Dancing Steel */
  register_special_effect( 120033, enchants::jade_spirit                );
  register_special_effect( 141178, enchants::jade_spirit                );
  register_special_effect( 104561, enchants::windsong                   );
  register_special_effect( 104428, "rppmhaste"                          ); /* Elemental Force */
  register_special_effect( 104441, enchants::rivers_song                );
  register_special_effect( 118314, enchants::colossus                   );

  /* Warlords of Draenor */
  register_special_effect( 159239, enchants::mark_of_the_shattered_hand );
  register_special_effect( 159243, enchants::mark_of_the_thunderlord    );
  register_special_effect( 159682, enchants::mark_of_warsong            );
  register_special_effect( 159683, enchants::mark_of_the_frostwolf      );
  register_special_effect( 159685, enchants::mark_of_blackrock          );
  register_special_effect( 156059, enchants::megawatt_filament          );
  register_special_effect( 156052, enchants::oglethorpes_missile_splitter );
  register_special_effect( 173286, enchants::hemets_heartseeker         );
  register_special_effect( 173321, enchants::mark_of_bleeding_hollow    );

  /* Engineering enchants */
  register_special_effect( 177708, "1PPM_109092Trigger"                 ); /* Mirror Scope */
  register_special_effect( 177707, "1PPM_109085Trigger"                 ); /* Lord Blastingtons Scope of Doom */
  register_special_effect(  95713, "1PPM_95712Trigger"                  ); /* Gnomish XRay */
  register_special_effect(  99622, "1PPM_99621Trigger"                  ); /* Flintlocks Woodchucker */

  /* Profession perks */
  register_special_effect( 105574, profession::zen_alchemist_stone      ); /* Zen Alchemist Stone (stat proc) */
  register_special_effect( 157136, profession::draenor_philosophers_stone ); /* Draenor Philosopher's Stone (stat proc) */
  register_special_effect(  55004, profession::nitro_boosts             );
  register_special_effect(  82626, profession::grounded_plasma_shield   );

  /**
   * Gems
   */

  // TODO: check why 20% PPM and not 100% from spell data?
  register_special_effect(  39958, "0.2PPM"                             ); /* Thundering Skyfire */
  register_special_effect(  55380, "0.2PPM"                             ); /* Thundering Skyflare */

  /* Generic special effects begin here */

  /* Racial special effects */
  register_special_effect( 5227,   racial::touch_of_the_grave );
  register_special_effect( 255669, racial::entropic_embrace );
  register_special_effect( 291628, racial::brush_it_off );
  register_special_effect( 292751, racial::zandalari_loa, true );
  register_special_effect( 312923, racial::combat_analysis );

  /* Generic "global scope" special effects */
  register_special_effect( 462854, generic::skyfury );
  register_special_effect( 63604, generic::enable_all_item_effects );
}

void unique_gear::unregister_special_effects()
{
  for ( auto& dbitem : __special_effect_db )
    delete dbitem.cb_obj;

  for ( auto& dbitem : __passive_effect_db )
    delete dbitem.cb_obj;
  }

action_t* unique_gear::create_action( player_t* player, util::string_view name, util::string_view options )
{
  if ( auto action = shadowlands::create_action( player, name, options ) )
    return action;
  else if ( auto action = thewarwithin::create_action( player, name, options ) )
    return action;
  else if ( auto action = midnight::create_action( player, name, options ) )
    return action;

  return nullptr;
}

void unique_gear::register_hotfixes()
{
  register_hotfixes_legion();
  register_hotfixes_bfa();
  shadowlands::register_hotfixes();
  dragonflight::register_hotfixes();
  thewarwithin::register_hotfixes();
  midnight::register_hotfixes();
}

void unique_gear::register_target_data_initializers( sim_t* sim )
{
  register_target_data_initializers_legion( sim );
  register_target_data_initializers_bfa( sim );
  azerite::register_azerite_target_data_initializers( sim );
  shadowlands::register_target_data_initializers( *sim );
  dragonflight::register_target_data_initializers( *sim );
  thewarwithin::register_target_data_initializers( *sim );
  midnight::register_target_data_initializers( *sim );
}

void unique_gear::register_actor_initializers( sim_t& sim )
{
  shadowlands::register_actor_initializers( sim );
  dragonflight::register_actor_initializers( sim );
  thewarwithin::register_actor_initializers( sim );
  midnight::register_actor_initializers( sim );
}

std::vector<special_effect_t*> unique_gear::find_special_effects( player_t* p, unsigned id, special_effect_e type )
{
  std::vector<special_effect_t*> effects;

  for ( auto e : p->special_effects )
  {
    if ( e->spell_id == id && ( type == SPECIAL_EFFECT_NONE || type == e->type ) )
    {
      effects.push_back( e );
    }
  }

  for ( const auto& item : p->items )
  {
    for ( auto e : item.parsed.special_effects )
    {
      if ( e->spell_id == id && ( type == SPECIAL_EFFECT_NONE || type == e->type ) )
      {
        effects.push_back( e );
      }
    }
  }

  return effects;
}

special_effect_t* unique_gear::find_special_effect( player_t* p, unsigned id, special_effect_e type )
{
  auto effects = unique_gear::find_special_effects( p, id, type );

  return effects.empty() ? nullptr : effects.front();
}

// Some special effects may use fallback initializers, where the fallback initializer is called if
// the special effect is not found on the actor. Typical cases include anything relating to
// class-specific special effects, where buffs for example should be unconditionally created for the
// actor. This method is called after the normal special effect initialization process finishes on
// the actor.
void unique_gear::initialize_special_effect_fallbacks( player_t* actor )
{
  special_effect_t fallback_effect( actor );

  // Generate an unique list of fallback spell ids
  std::vector<unsigned> fallback_ids;
  range::for_each( __fallback_effect_db, [ &fallback_ids ]( const special_effect_db_item_t& elem ) {
    if ( range::find( fallback_ids, elem.spell_id ) == fallback_ids.end() )
    {
      fallback_ids.push_back( elem.spell_id );
    }
  });

  // Check all fallback ids
  for ( auto fallback_id : fallback_ids )
  {
    // Actor already has a special effect with the fallback id, so don't do anything
    if ( find_special_effect( actor, fallback_id ) )
    {
      continue;
    }

    fallback_effect.reset();
    fallback_effect.spell_id = fallback_id;
    // TODO: Is this really needed?
    fallback_effect.source = SPECIAL_EFFECT_SOURCE_FALLBACK;
    fallback_effect.type = SPECIAL_EFFECT_FALLBACK;

    // Get all registered fallback effects for the spell (fallback) id
    auto dbitems = find_fallback_effect_db_item( fallback_id );
    // .. nothing found, continue
    if ( dbitems.empty() )
    {
      continue;
    }

    // For all registered fallback effects
    for ( const auto& dbitem: dbitems )
    {
      // Ensure that the fallback effect is actually valid for the special effect (actor)
      if ( ! dbitem -> cb_obj -> valid( fallback_effect ) )
      {
        continue;
      }

      fallback_effect.custom_init_object.push_back( dbitem -> cb_obj );
    }

    if ( !fallback_effect.custom_init_object.empty() )
    {
      actor -> special_effects.push_back( new special_effect_t( fallback_effect ) );
    }
  }
}

namespace
{
bool cmp_special_effect( const special_effect_db_item_t& a, const special_effect_db_item_t& b )
{
  if ( &a == &b )
    return false;

  if ( a.spell_id == b.spell_id )
  {
    if ( ! a.encoded_options.empty() && b.encoded_options.empty() )
    {
      return true;
    }
    else if ( a.encoded_options.empty() && ! b.encoded_options.empty() )
    {
      return false;
    }
    else if ( ! a.encoded_options.empty() && ! b.encoded_options.empty() )
    {
      return a.encoded_options < b.encoded_options;
    }

    assert( a.cb_obj && b.cb_obj );
    // Note, descending priority order
    return a.cb_obj -> priority > b.cb_obj -> priority;
  }

  return a.spell_id < b.spell_id;
}

} // unnamed namespace ends

void unique_gear::sort_special_effects()
{
  range::sort( __special_effect_db, cmp_special_effect );
  range::sort( __fallback_effect_db, cmp_special_effect );
  range::sort( __passive_effect_db, cmp_special_effect );
}

bool unique_gear::has_role_mult( player_t* player, const spell_data_t* s_data )
{
  // Failsafe if driver is spell_data_t::nil() or spell_data_t::not_found()
  if ( !s_data->ok() )
    return false;

  auto vars = player->dbc->spell_desc_vars( s_data->id() ).desc_vars();
  if( !vars )
    return false;

  std::cmatch m;
  std::regex get_var( R"(\$(?:healing)?rolemult=\$(.*))" );

  return std::regex_search( vars, m, get_var );
}

bool unique_gear::has_role_mult( const special_effect_t& effect )
{
  return has_role_mult( effect.player, effect.driver() );
}

double unique_gear::role_mult( player_t* player, const spell_data_t* s_data )
{
  static constexpr const char* role_mult_str =
    "$rolemult=$?a137048|a137028|a137023|a137010|a212613|a137008|a137039|a137031|a137032|a137029|a137024|a137024|"
    "a356810|a137012[${0.66}.2][${1}]";

  double mult = 1.0;
  auto vars = s_data ? player->dbc->spell_desc_vars( s_data->id() ).desc_vars() : role_mult_str;

  assert( vars && "No spell description variables found. role_mult( player_t* ) can provide a default value." );
  if ( vars )
  {
    std::cmatch m;
    std::regex get_var( R"(\$(?:healing)?rolemult=\$(.*))" );  // find the $rolemult= variable
    if ( std::regex_search( vars, m, get_var ) )
    {
      const auto var = m.str( 1 );
      std::regex get_role( R"(\??((?:a\d+\|?)*)\[\$\{([\d\.]+)\}[\d\.]*\])" );  // find each role group
      std::sregex_iterator role_it( var.begin(), var.end(), get_role );
      for ( std::sregex_iterator i = role_it; i != std::sregex_iterator(); i++ )
      {
        mult = util::to_double( i->str( 2 ) );
        const auto role = i->str( 1 );
        std::regex get_spec( R"(a(\d+))" );  // find each spec spell id
        std::sregex_iterator spec_it( role.begin(), role.end(), get_spec );
        for ( std::sregex_iterator j = spec_it; j != std::sregex_iterator(); j++ )
        {
          if ( util::to_unsigned_ignore_error( j->str( 1 ), 0u ) == player->spec_spell->id() )
          {
            player->sim->print_debug( "parsed role multiplier for spell '{}': {}",
                                      s_data ? s_data->name_cstr() : "none", mult );
            return mult;
          }
        }
      }
    }
  }

  return mult;
}

double unique_gear::role_mult( const special_effect_t& effect )
{
  return role_mult( effect.player, effect.driver() );
}

const spell_data_t* unique_gear::spell_from_spell_text( const special_effect_t& e )
{
  if ( auto desc = e.player->dbc->spell_text( e.spell_id ).desc() )
  {
    std::cmatch m;
    std::regex r( R"(\$\?a)" + std::to_string( e.player->spec_spell->id() ) + R"(\[\$@spellname([0-9]+)\]\[\])" );
    if ( std::regex_search( desc, m, r ) )
    {
      auto id = as<unsigned>( std::stoi( m.str( 1 ) ) );
      auto spell = e.player->find_spell( id );

      e.player->sim->print_debug( "parsed spell for special effect '{}': {}", e.name(), *spell );
      return spell;
    }
  }

  return spell_data_t::nil();
}

std::vector<unsigned> unique_gear::equipped_gem_list( player_t* player, util::span<const unsigned> gem_desc_id )
{
  std::vector<unsigned> gems;

  for ( const auto& item : player->items )
  {
    for ( auto gem_id : item.parsed.gem_id )
    {
      if ( gem_id )
      {
        const auto& _gem = player->dbc->item( gem_id );
        const auto& _prop = player->dbc->gem_property( _gem.gem_properties );
        for ( auto g : gem_desc_id )
        {
          if ( _prop.desc_id == g )
          {
            gems.push_back( g );
            break;
          }
        }
      }
    }
  }

  return gems;
}

std::vector<unsigned> unique_gear::unique_gem_list( player_t* player, util::span<const unsigned> gem_desc_id )
{
  auto _list = equipped_gem_list( player, gem_desc_id );
  range::sort( _list );

  auto it = range::unique( _list );
  _list.erase( it, _list.end() );

  return _list;
}
