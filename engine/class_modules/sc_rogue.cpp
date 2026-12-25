// ==========================================================================
// Dedmonwakeen's DPS-DPM Simulator.
// Send questions to natehieter@gmail.com
// ==========================================================================

#include "simulationcraft.hpp"
// BracketSim legacy compatibility: Shadowlands conduits. Values live in
// legacy_conduits.hpp because Midnight ships neither the ConduitRank table nor
// most conduit spells, and the client's own conduit tooltips are stale - a live
// in-game test proved the archived 9.2.7 numbers are what the game runs.
#include "player/legacy_conduits.hpp"
#include "util/util.hpp"
#include "class_modules/apl/apl_rogue.hpp"

namespace { // UNNAMED NAMESPACE

// Forward Declarations
class rogue_t;

constexpr double COMBO_POINT_MAX = 5;

enum class secondary_trigger
{
  NONE = 0U,
  SINISTER_STRIKE,
  SECRET_TECHNIQUE,
  SECRET_TECHNIQUE_CLONE,
  INTERNAL_BLEEDING,
  MAIN_GAUCHE,
  FAN_THE_HAMMER,
  CONCEALED_BLUNDERBUSS,
  COUP_DE_GRACE,
  HAND_OF_FATE,
  KILLING_SPREE,
  SCOUNDREL_STRIKE,
  SHADOW_CLONE,
  SHADOWED_FINISHERS,
  LEGACY_REPLICATING_SHADOWS,
  VOID_BULLET
};

enum stealth_type_e
{
  STEALTH_NORMAL = 0x01,
  STEALTH_VANISH = 0x02,
  STEALTH_SHADOWMELD = 0x04,
  STEALTH_SUBTERFUGE = 0x08,
  STEALTH_SHADOW_DANCE = 0x10,
  STEALTH_IMPROVED_GARROTE = 0x20,

  STEALTH_BASIC = ( STEALTH_NORMAL | STEALTH_VANISH ),            // Normal + Vanish
  STEALTH_ROGUE = ( STEALTH_SUBTERFUGE | STEALTH_SHADOW_DANCE ),  // Subterfuge + Shadowdance

  // All Stealth states that enable Stealth ability stance masks
  STEALTH_STANCE = ( STEALTH_BASIC | STEALTH_ROGUE | STEALTH_SHADOWMELD ),

  STEALTH_ALL = 0xFF
};

struct fatebound_t
{
  enum coinflip_e { HEADS, TAILS, EDGE };
  static const char* coinflip_string( coinflip_e coinflip )
  {
    switch ( coinflip )
    {
      case HEADS: return "heads";
      case TAILS: return "tails";
      case EDGE:  return "edge";
      default:    return "unknown";
    }
  }
};

namespace actions
{
  struct rogue_attack_t;
  struct rogue_heal_t;
  struct rogue_spell_t;

  struct rogue_poison_t;
  struct melee_t;
  struct shadow_blades_attack_t;
}

enum current_weapon_e
{
  WEAPON_PRIMARY = 0U,
  WEAPON_SECONDARY
};

enum weapon_slot_e
{
  WEAPON_MAIN_HAND = 0U,
  WEAPON_OFF_HAND
};

struct weapon_info_t
{
  // State of the hand, i.e., primary or secondary weapon currently equipped
  current_weapon_e     current_weapon;
  // Pointers to item data
  const item_t*        item_data[ 2 ];
  // Computed weapon data
  weapon_t             weapon_data[ 2 ];
  // Computed stats data
  gear_stats_t         stats_data[ 2 ];
  // Callbacks, associated with special effects on each weapons
  std::vector<dbc_proc_callback_t*> cb_data[ 2 ];

  // Item data storage for secondary weapons
  item_t               secondary_weapon_data;

  // Protect against multiple initialization since the init is done in an action_t object.
  bool                 initialized;

  // Track secondary weapon uptime through a buff
  buff_t*              secondary_weapon_uptime;

  weapon_info_t() :
    current_weapon( WEAPON_PRIMARY ), initialized( false ), secondary_weapon_uptime( nullptr )
  {
    range::fill( item_data, nullptr );
  }

  weapon_slot_e slot() const;
  void initialize();
  void reset();

  // Enable/disable callbacks on the primary/secondary weapons.
  void callback_state( current_weapon_e weapon, bool state );
};

namespace buffs {
  struct rogue_buff_t : public buff_t
  {
    rogue_buff_t( player_t* p , util::string_view name, const spell_data_t* spell_data ) :
      buff_t( p->sim, p, p, name, spell_data, nullptr )
    {}
  };
}

// ==========================================================================
// Rogue Target Data
// ==========================================================================

class rogue_td_t : public actor_target_data_t
{
  std::vector<dot_t*> bleeds;
  std::vector<dot_t*> poison_dots;
  std::vector<buff_t*> poison_debuffs;

public:
  unsigned legacy_akaari_gen = 0;  // BracketSim 25 Nov 2026 (audit #51): latest Akaari's Soul Fragment refresh

  struct dots_t
  {
    dot_t* deadly_poison;
    dot_t* deathmark;
    dot_t* garrote;
    dot_t* goremaws_bite;
    dot_t* internal_bleeding;
    dot_t* killing_spree; // Strictly speaking, this should probably be on player
    dot_t* kingsbane;
    dot_t* mutilated_flesh;
    dot_t* rupture;
  } dots;

  struct debuffs_t
  {
    buff_t* amplifying_poison;
    buff_t* atrophic_poison;
    buff_t* between_the_eyes;
    buff_t* caustic_spatter;
    buff_t* crippling_poison;
    damage_buff_t* deathmark;
    buff_t* deathstalkers_mark;
    damage_buff_t* fazed;
    buff_t* numbing_poison;
    buff_t* wound_poison;
    buff_t* banshees_blight; // BracketSim legacy: Edge of Night
    buff_t* legacy_well_placed_steel; // BracketSim legacy: conduit 238
    buff_t* legacy_vendetta;          // BracketSim legacy: Vendetta (79140, 9.2.7), for Vision of Perfection
  } debuffs;

  rogue_td_t( player_t* target, rogue_t* source );

  timespan_t lethal_poison_remains() const
  {
    if ( dots.deadly_poison->is_ticking() )
      return dots.deadly_poison->remains();

    if ( debuffs.wound_poison->check() )
      return debuffs.wound_poison->remains();

    if ( debuffs.amplifying_poison->check() )
      return debuffs.amplifying_poison->remains();

    return 0_s;
  }

  timespan_t non_lethal_poison_remains() const
  {
    if ( debuffs.atrophic_poison->check() )
      return debuffs.atrophic_poison->remains();

    if ( debuffs.crippling_poison->check() )
      return debuffs.crippling_poison->remains();

    if ( debuffs.numbing_poison->check() )
      return debuffs.numbing_poison->remains();

    return 0_s;
  }

  bool is_lethal_poisoned() const
  {
    return dots.deadly_poison->is_ticking() || debuffs.amplifying_poison->check() || debuffs.wound_poison->check();
  }

  bool is_non_lethal_poisoned() const
  {
    return debuffs.atrophic_poison->check() || debuffs.crippling_poison->check() || debuffs.numbing_poison->check();
  }

  bool is_poisoned() const
  {
    return is_lethal_poisoned() || is_non_lethal_poisoned();
  }

  bool is_bleeding() const
  {
    for ( auto b : bleeds )
    {
      if ( b->is_ticking() )
        return true;
    }
    return false;
  }

  int total_bleeds() const
  {
    // TOCHECK -- Confirm all these things count as intended
    return as<int>( range::count_if( bleeds, []( dot_t* dot ) { return dot->is_ticking(); } ) );
  }

  int total_poisons() const
  {
    // TOCHECK -- Confirm all these things count as intended
    return as<int>( range::count_if( poison_dots, []( dot_t* d ) { return d->is_ticking(); } ) +
                    range::count_if( poison_debuffs, []( buff_t* b ) { return b->check(); } ) );
  }

  // Total count of active DoT effects that contribute towards the Lethal Dose talent
  int lethal_dose_count() const
  {
    return total_bleeds() + total_poisons();
  }
};

// ==========================================================================
// Rogue
// ==========================================================================

class rogue_t : public player_t
{
  // Ready trigger energy threshold
  double rogue_ready_trigger_threshold;

public:

  // Event for tracking stance swap latency
  bool waiting_for_stance_delay_ready_event;

  // Venomous Wounds energy refund overflow
  double venomous_wounds_accumulator;

  // Deadly Pursuit CDR list
  std::vector<cooldown_t*> deadly_pursuit_cooldowns;

  // Shadow Techniques swing counter;
  unsigned shadow_techniques_counter;

  // Danse Macabre Ability ID Tracker
  std::vector<unsigned> danse_macabre_tracker;

  buff_t* deathstalkers_mark_debuff;

  // Active
  struct
  {
    actions::rogue_poison_t* lethal_poison = nullptr;
    actions::rogue_poison_t* lethal_poison_dtb = nullptr;
    actions::rogue_poison_t* nonlethal_poison = nullptr;
    actions::rogue_poison_t* nonlethal_poison_dtb = nullptr;
    actions::rogue_attack_t* bloodfang = nullptr;
    actions::rogue_attack_t* blade_flurry = nullptr;
    actions::rogue_attack_t* caustic_spatter = nullptr;
    actions::rogue_attack_t* concealed_blunderbuss = nullptr;
    actions::rogue_attack_t* echoing_reprimand = nullptr;
    actions::rogue_attack_t* legacy_flagellation_lash = nullptr;
    actions::rogue_attack_t* fan_the_hammer = nullptr;
    actions::rogue_attack_t* goremaws_bite = nullptr;
    actions::rogue_attack_t* internal_bleeding = nullptr;
    actions::rogue_attack_t* lashe_macabre = nullptr;
    actions::rogue_attack_t* lingering_shadow = nullptr;
    actions::rogue_attack_t* main_gauche = nullptr;
    actions::rogue_attack_t* poison_bomb = nullptr;
    actions::rogue_attack_t* secondary_poisoning = nullptr;
    actions::rogue_attack_t* void_bullet = nullptr;
    actions::shadow_blades_attack_t* shadow_blades_attack = nullptr;
    actions::rogue_spell_t* thistle_tea_auto = nullptr;

    // Legacy Azerite (Battle for Azeroth)
    actions::rogue_attack_t* legacy_double_dose = nullptr;
    actions::rogue_attack_t* legacy_replicating_shadows = nullptr;
    actions::rogue_attack_t* legacy_nothing_personal = nullptr;
    // BracketSim legacy compatibility: Akaari's Soul Fragment (runeforge 7124).
    actions::rogue_attack_t* legacy_akaaris_shadowstrike = nullptr;

    residual_action::residual_periodic_action_t<spell_t>* doomblade = nullptr;

    struct 
    {
      actions::rogue_attack_t* dispatch = nullptr;
      actions::rogue_attack_t* coup_de_grace = nullptr;
    } scoundrel_strike;
    struct
    {
      actions::rogue_attack_t* backstab = nullptr;
      actions::rogue_attack_t* black_powder = nullptr;
      actions::rogue_attack_t* coup_de_grace = nullptr;
      actions::rogue_attack_t* eviscerate = nullptr;
      actions::rogue_attack_t* gloomblade = nullptr;
      actions::rogue_attack_t* goremaws_bite = nullptr;
      actions::rogue_attack_t* secret_technique = nullptr;
      actions::rogue_attack_t* shadowstrike = nullptr;
      actions::rogue_attack_t* shuriken_storm = nullptr;
      actions::rogue_attack_t* shuriken_tornado = nullptr;
      actions::rogue_attack_t* shuriken_toss = nullptr;
      struct
      {
        actions::rogue_attack_t* backstab = nullptr;
        actions::rogue_attack_t* gloomblade = nullptr;
        actions::rogue_attack_t* shadowstrike = nullptr;
      } weaponmaster;
    } shadow_clone_attack;
    struct
    {
      actions::rogue_attack_t* deathstalkers_mark = nullptr;
      actions::rogue_attack_t* hunt_them_down = nullptr;
      actions::rogue_attack_t* mass_casualty = nullptr;
      actions::rogue_attack_t* singular_focus = nullptr;
    } deathstalker;
    struct
    {
      actions::rogue_attack_t* fatebound_coin_tails = nullptr;
      actions::rogue_attack_t* lucky_coin = nullptr;
    } fatebound;
    struct
    {
      actions::rogue_attack_t* nimble_flurry = nullptr;
      actions::rogue_attack_t* unseen_blade = nullptr;
    } trickster;
  } active;

  // Autoattacks
  action_t* auto_attack;
  actions::melee_t* melee_main_hand;
  actions::melee_t* melee_off_hand;

  // Is using stealth during combat allowed? Relevant for Dungeon sims.
  bool restealth_allowed;

  // Experimental weapon swapping
  std::array<weapon_info_t, 2> weapon_data;

  // Buffs
  struct buffs_t
  {
    // Baseline
    // Shared
    buff_t* feint;
    buff_t* shadowstep;
    buff_t* sprint;
    buff_t* stealth;
    buff_t* vanish;
    buff_t* master_assassins_mark;
    buff_t* master_assassins_mark_aura;
    // BracketSim legacy compatibility: Battle for Azeroth Azerite traits.
    buff_t* blade_in_the_shadows;
    buff_t* brigands_blitz;
    buff_t* brigands_blitz_driver;
    buff_t* deadshot;
    buff_t* double_dose;
    buff_t* keep_your_wits_about_you;
    buff_t* nights_vengeance;
    buff_t* nothing_personal;
    buff_t* paradise_lost;
    buff_t* perforate;
    buff_t* legacy_scent_of_blood;
    // BracketSim legacy (12 Nov 2026): Sepsis's free use of a stealth ability (347037, 5 s).
    buff_t* legacy_sepsis_stealth = nullptr;
    buff_t* snake_eyes;
    buff_t* legacy_the_first_dance;
    buff_t* legacy_double_dose;
    buff_t* legacy_flagellation;
    buff_t* legacy_flagellation_persist = nullptr;  // Audit 4: 345569, the Haste kept 12 sec after Flagellation
    // Assassination
    buff_t* envenom;
    // Outlaw
    buffs::rogue_buff_t* adrenaline_rush;
    damage_buff_t* between_the_eyes;
    buffs::rogue_buff_t* blade_flurry;
    buff_t* blade_rush;
    buff_t* deadly_pursuit;
    buff_t* deadly_pursuit_cdr;
    buff_t* deadly_pursuit_tracker;
    buff_t* opportunity;
    buff_t* roll_the_bones;
    buff_t* concealed_blunderbuss;
    buff_t* greenskins_wickers;
    buff_t* guile_charm_insight_1;
    buff_t* guile_charm_insight_2;
    buff_t* guile_charm_insight_3;
    // Roll the bones buffs
    buff_t* one_of_a_kind;
    damage_buff_t* double_trouble;
    damage_buff_t* triple_threat;
    damage_buff_t* jackpot;
    // Subtlety
    buff_t* ancient_arts;
    buff_t* find_weakness;
    buff_t* shadow_blades;
    buff_t* shadow_dance;

    // Talents
    // Shared
    std::vector<buff_t*> supercharger;

    damage_buff_t* acrobatic_strikes;
    damage_buff_t* cold_blood;
    buff_t* subterfuge;
    buff_t* echoing_reprimand;

    // Hero
    // Deathstalker
    buff_t* darkest_night;
    damage_buff_t* lingering_darkness;
    damage_buff_t* lingering_darkness_dark_brew;
    damage_buff_t* momentum_of_despair;
    damage_buff_t* symbolic_victory;
    damage_buff_t* unshakeable_drive;

    // Fatebound
    buff_t* fatebound_coin_flips;
    damage_buff_t* fatebound_coin_heads;
    buff_t* fatebound_coin_tails;
    stat_buff_t* fatebound_lucky_coin;

    // Trickster
    buff_t* cloud_cover;
    buff_t* disorienting_strikes;
    buff_t* escalating_blade;
    damage_buff_t* flawless_form;
    buff_t* unseen_blade_cd;
    
    // Assassination
    buff_t* blindside;
    damage_buff_t* finish_the_job;
    buff_t* improved_garrote;
    buff_t* improved_garrote_aura;
    damage_buff_t* inspiring_strike;
    damage_buff_t* kingsbane;
    stat_buff_t* regicides_reward;
    buff_t* scent_of_blood;

    // Outlaw
    buff_t* audacity;
    buff_t* gravedigger;
    buff_t* killing_spree;
    buff_t* loaded_dice;
    buff_t* palmed_bullets;
    buffs::rogue_buff_t* slice_and_dice;
    damage_buff_t* zero_in;

    // Subtlety
    buff_t* lingering_shadow;
    buff_t* master_of_shadows;
    buff_t* premeditation;
    damage_buff_t* shadow_focus;
    buff_t* secret_technique;   // Only to simplify APL tracking
    buff_t* shadow_techniques;  // Internal tracking buff
    buff_t* shot_in_the_dark;
    damage_buff_t* silent_storm;
    buff_t* the_first_dance;
    damage_buff_t* the_rotten;

    // Set Bonuses
    damage_buff_t* mid1_outlaw_4pc;
    damage_buff_t* mid2_assassination_2pc;
    buff_t* mid2_outlaw_4pc;
    damage_buff_t* mid3_outlaw_4pc;
    buff_t* mid3_subtlety_2pc;

    // BracketSim legacy compatibility: second wave of Shadowlands runeforges.
    buff_t* legacy_deathly_shadows;
    std::vector<buff_t*> legacy_echoing_reprimand;  // 2/3/4/5 CP, 25 Nov 2026 (audit #48)
    buff_t* legacy_finality_eviscerate;
    buff_t* legacy_finality_rupture;
    buff_t* legacy_finality_black_powder;
    buff_t* legacy_dashing_scoundrel;
    // BracketSim legacy compatibility: Deeper Daggers (conduit 245).
    buff_t* legacy_deeper_daggers;
    // BracketSim legacy compatibility: Perforated Veins (conduit 248).
    buff_t* legacy_perforated_veins;
  } buffs;

  // Cooldowns
  struct cooldowns_t
  {
    cooldown_t* stealth;

    cooldown_t* adrenaline_rush;
    // BracketSim legacy compatibility: Obedience shortens this one.
    cooldown_t* legacy_flagellation = nullptr;
    cooldown_t* between_the_eyes;
    cooldown_t* blade_flurry;
    cooldown_t* blade_rush;
    cooldown_t* blind;
    cooldown_t* cloak_of_shadows;
    cooldown_t* dance_macabre_icd;
    cooldown_t* deathmark;
    cooldown_t* evasion;
    cooldown_t* feint;
    cooldown_t* garrote;
    cooldown_t* goremaws_bite;
    cooldown_t* gouge;
    cooldown_t* grappling_hook;
    cooldown_t* keep_it_rolling;
    cooldown_t* killing_spree;
    cooldown_t* kingsbane;
    cooldown_t* roll_the_bones;
    cooldown_t* secret_technique;
    cooldown_t* shadow_blades;
    cooldown_t* shadow_dance;
    cooldown_t* shadow_techniques_icd;
    cooldown_t* shadowstep;
    cooldown_t* shiv;
    cooldown_t* sprint;
    cooldown_t* thistle_tea;
    cooldown_t* unseen_blade_icd;
    cooldown_t* vanish;

    target_specific_cooldown_t* cloud_cover;
    target_specific_cooldown_t* weaponmaster;
    
  } cooldowns;

  // Gains
  struct gains_t
  {
    // BracketSim legacy compatibility: Battle for Azeroth Azerite traits.
    gain_t* legacy_ace_up_your_sleeve;
    gain_t* legacy_shrouded_suffocation;
    gain_t* legacy_the_first_dance;

    gain_t* adrenaline_rush;
    gain_t* adrenaline_rush_expiry;
    gain_t* blade_rush;
    gain_t* darkest_night;
    gain_t* dashing_scoundrel;
    gain_t* fatal_flourish;
    gain_t* flickering_steel;
    gain_t* energy_refund;
    gain_t* implacable;
    gain_t* master_of_shadows;
    gain_t* venomous_wounds;
    gain_t* venomous_wounds_death;
    gain_t* relentless_strikes;
    gain_t* rush_to_the_inevitable;
    gain_t* slice_and_dice;

    // CP Gains
    gain_t* ace_up_your_sleeve;
    gain_t* gravedigger;
    gain_t* improved_adrenaline_rush;
    gain_t* improved_ambush;
    gain_t* killing_spree;
    gain_t* poisoners_drive;
    gain_t* premeditation;
    gain_t* quick_draw;
    gain_t* roll_the_bones;
    gain_t* ruthlessness;
    gain_t* seal_fate;
    gain_t* shadow_techniques;
    gain_t* shadow_techniques_ancient_arts;
    gain_t* shadow_blades;
    gain_t* shrouded_suffocation;
    gain_t* deal_fate;
    
    gain_t* mid3_assassination_2pc;
    gain_t* mid3_outlaw_2pc;

    // BracketSim legacy compatibility: Deathly Shadows (Shadowlands runeforge).
    gain_t* legacy_deathly_shadows;
  } gains;

  // Spell Data
  struct spells_t
  {
    // Core Class Spells
    const spell_data_t* ambush;
    const spell_data_t* cheap_shot;
    const spell_data_t* cold_blood_buff;
    const spell_data_t* crimson_vial;           // No implementation
    const spell_data_t* crippling_poison;
    const spell_data_t* detection;
    const spell_data_t* distract;
    const spell_data_t* echoing_reprimand_buff;
    const spell_data_t* echoing_reprimand_damage;
    const spell_data_t* instant_poison;
    const spell_data_t* kick;
    const spell_data_t* kidney_shot;
    const spell_data_t* shadowstep;
    const spell_data_t* slice_and_dice;
    const spell_data_t* sprint;
    const spell_data_t* stealth;
    const spell_data_t* thistle_tea;
    const spell_data_t* vanish;
    const spell_data_t* wound_poison;
    const spell_data_t* feint;
    const spell_data_t* sap;

    // Class Passives
    const spell_data_t* all_rogue;
    const spell_data_t* cut_to_the_chase;
    const spell_data_t* fleet_footed;           // DFALPHA: Duplicate passive?

    // Background Spells
    const spell_data_t* leeching_poison_buff;
    const spell_data_t* recuperator_heal;
    const spell_data_t* shadowstep_buff;
    const spell_data_t* subterfuge_buff;
    const spell_data_t* vanish_buff;

    // Hero Spells
    const spell_data_t* cloud_cover_buff;
    const spell_data_t* cloud_cover_aura;
    const spell_data_t* coup_de_grace;
    const spell_data_t* coup_de_grace_damage_1;
    const spell_data_t* coup_de_grace_damage_2;
    const spell_data_t* coup_de_grace_damage_3;
    const spell_data_t* coup_de_grace_damage_bonus_1;
    const spell_data_t* coup_de_grace_damage_bonus_2;
    const spell_data_t* coup_de_grace_damage_bonus_3;
    const spell_data_t* darkest_night_buff;
    const spell_data_t* deathstalkers_mark_damage;
    const spell_data_t* deathstalkers_mark_debuff;
    const spell_data_t* deal_fate_energize;
    const spell_data_t* escalating_blade_buff;
    const spell_data_t* fatebound_coin_flips;
    const spell_data_t* fatebound_coin_heads_buff;
    const spell_data_t* fatebound_coin_tails_buff;
    const spell_data_t* fatebound_coin_tails;
    const spell_data_t* fatebound_lucky_coin_buff;
    const spell_data_t* fazed_debuff;
    const spell_data_t* flawless_form_buff;
    const spell_data_t* hunt_them_down_damage;
    const spell_data_t* lingering_darkness_buff;
    const spell_data_t* mass_casualty_damage;
    const spell_data_t* momentum_of_despair_buff;
    const spell_data_t* nimble_flurry_damage;
    const spell_data_t* singular_focus_damage;
    const spell_data_t* symbolic_victory_buff;
    const spell_data_t* unseen_blade;
    const spell_data_t* unseen_blade_buff;
    const spell_data_t* unshakeable_drive_buff;

  } spell;

  // Spec Spell Data
  struct spec_t
  {
    // Assassination Spells
    const spell_data_t* assassination_rogue;
    const spell_data_t* envenom;
    const spell_data_t* fan_of_knives;
    const spell_data_t* garrote;
    const spell_data_t* mutilate;
    const spell_data_t* poisoned_knife;

    const spell_data_t* amplifying_poison_debuff;
    const spell_data_t* blindside_buff;
    const spell_data_t* caustic_spatter_buff;
    const spell_data_t* caustic_spatter_damage;
    double dashing_scoundrel_gain = 0.0;
    const spell_data_t* deadly_poison_instant;
    const spell_data_t* doomblade_debuff;
    const spell_data_t* finish_the_job_buff;
    const spell_data_t* improved_garrote_buff;
    const spell_data_t* implacable_damage;
    const spell_data_t* implacable_damage_physical;
    const spell_data_t* implacable_damage_nature;
    const spell_data_t* implacable_energize;
    const spell_data_t* internal_bleeding_debuff;
    const spell_data_t* kingsbane_buff;
    const spell_data_t* poison_bomb_driver;
    const spell_data_t* poison_bomb_damage;
    const spell_data_t* poisoners_drive_energize;
    const spell_data_t* regicides_reward_buff;
    const spell_data_t* scent_of_blood_buff;
    const spell_data_t* secondary_poisoning_damage;
    const spell_data_t* zoldyck_insignia;

    // Outlaw Spells
    const spell_data_t* outlaw_rogue;
    const spell_data_t* between_the_eyes;
    const spell_data_t* dispatch;
    const spell_data_t* pistol_shot;
    const spell_data_t* sinister_strike;
    const spell_data_t* roll_the_bones;
    const spell_data_t* restless_blades;
    const spell_data_t* blade_flurry;

    const spell_data_t* ace_up_your_sleeve_energize;
    const spell_data_t* acrobatic_strikes_buff;
    const spell_data_t* audacity_buff;
    const spell_data_t* blade_flurry_attack;
    const spell_data_t* blade_flurry_instant_attack;
    const spell_data_t* blade_rush_attack;
    const spell_data_t* blade_rush_energize;
    const spell_data_t* deadly_pursuit_buff;
    const spell_data_t* deadly_pursuit_cdr_buff;
    const spell_data_t* flickering_steel_energize;
    const spell_data_t* gravedigger_buff;
    const spell_data_t* gravedigger_energize;
    const spell_data_t* improved_adrenaline_rush_energize;
    const spell_data_t* killing_spree_mh_attack;
    const spell_data_t* killing_spree_oh_attack;
    const spell_data_t* killing_spree_energize;
    const spell_data_t* opportunity_buff;
    const spell_data_t* palmed_bullets_buff;
    const spell_data_t* quick_draw_energize;
    const spell_data_t* scoundrel_strike_attack;
    const spell_data_t* sinister_strike_extra_attack;  
    const spell_data_t* zero_in_buff;

    const spell_data_t* one_of_a_kind;
    const spell_data_t* double_trouble;
    const spell_data_t* triple_threat;
    const spell_data_t* jackpot;

    // Subtlety Spells
    const spell_data_t* subtlety_rogue;
    const spell_data_t* backstab;
    const spell_data_t* black_powder;
    const spell_data_t* eviscerate;
    const spell_data_t* secret_technique;
    const spell_data_t* shadow_dance;         // Baseline charge increase passive
    const spell_data_t* shadow_techniques;
    const spell_data_t* shadowstrike;
    const spell_data_t* shuriken_storm;
    const spell_data_t* shuriken_storm_rank_2;
    const spell_data_t* shuriken_toss;

    const spell_data_t* ancient_arts_buff;
    const spell_data_t* black_powder_shadow_attack;
    const spell_data_t* deepening_shadows_buff;
    const spell_data_t* eviscerate_shadow_attack;
    const spell_data_t* find_weakness_buff;
    const spell_data_t* goremaws_bite_finisher_damage;
    const spell_data_t* goremaws_bite_finisher_debuff;
    const spell_data_t* master_of_shadows_buff;
    const spell_data_t* premeditation_buff;
    const spell_data_t* relentless_strikes_energize;
    const spell_data_t* lashe_macabre_attack;
    const spell_data_t* lingering_shadow_attack;
    const spell_data_t* lingering_shadow_buff;
    const spell_data_t* secret_technique_attack;
    const spell_data_t* secret_technique_clone_attack;
    const spell_data_t* secret_technique_clone_trigger_1;
    const spell_data_t* secret_technique_clone_trigger_2;
    const spell_data_t* secret_technique_clone_trigger_ancient_arts;
    const spell_data_t* shadow_blades_attack;
    const spell_data_t* shadow_focus_buff;
    const spell_data_t* shadow_techniques_energize;
    const spell_data_t* shadowstrike_stealth_buff;
    const spell_data_t* shot_in_the_dark_buff;
    const spell_data_t* silent_storm_buff;
    const spell_data_t* the_first_dance_buff;

    const spell_data_t* shadow_clone_backstab_attack;
    const spell_data_t* shadow_clone_black_powder_attack;
    const spell_data_t* shadow_clone_eviscerate_attack;
    const spell_data_t* shadow_clone_gloomblade_attack;
    const spell_data_t* shadow_clone_goremaws_bite_attack;
    const spell_data_t* shadow_clone_secret_technique_attack;
    const spell_data_t* shadow_clone_shadowstrike_attack;
    const spell_data_t* shadow_clone_shuriken_storm_attack;
    const spell_data_t* shadow_clone_shuriken_toss_attack;

    // Multi-Spec
    const spell_data_t* rupture;      // Assassination + Subtlety
    const spell_data_t* shadowstep;   // Assassination + Subtlety, baseline charge increase passive

    // Set Bonuses
    const spell_data_t* mid2_outlaw_4pc_buff;
    const spell_data_t* mid3_assassination_2pc_attack;
    const spell_data_t* mid3_assassination_2pc_energize;
    const spell_data_t* mid3_outlaw_2pc_attack;
    const spell_data_t* mid3_outlaw_2pc_energize;
    const spell_data_t* mid3_outlaw_4pc_buff;
    const spell_data_t* mid3_subtlety_2pc_buff;
    const spell_data_t* mid3_subtlety_4pc_attack;
    const spell_data_t* mid3_subtlety_4pc_clone_trigger;
  } spec;

  // Talents
  struct talents_t
  {
    struct class_talents_t
    {
      player_talent_t shiv;
      player_talent_t blind;                    // No implementation
      player_talent_t cloak_of_shadows;         // No implementation

      player_talent_t evasion;                  // No implementation
      player_talent_t gouge;
      player_talent_t airborne_irritant;        // No implementation
      player_talent_t thrill_seeking;

      player_talent_t master_poisoner;          // No implementation
      player_talent_t elusiveness;              // No implementation
      player_talent_t cheat_death;              // No implementation
      player_talent_t blackjack;                // No implementation
      player_talent_t tricks_of_the_trade;      // No implementation

      player_talent_t improved_wound_poison;
      player_talent_t nimble_fingers;
      player_talent_t improved_sprint;
      player_talent_t shadowrunner;
      
      player_talent_t superior_mixture;         // No implementation
      player_talent_t fleet_footed;             // No implementation
      player_talent_t iron_stomach;             // No implementation
      player_talent_t unbreakable_stride;       // No implementation
      player_talent_t featherfoot;

      player_talent_t numbing_poison;
      player_talent_t atrophic_poison;
      player_talent_t deadened_nerves;          // No implementation
      player_talent_t graceful_guile;           // No implementation
      player_talent_t stillshroud;              // No implementation

      player_talent_t deadly_precision;
      player_talent_t virulent_poisons;
      player_talent_t improved_ambush;
      player_talent_t tight_spender;

      player_talent_t swift_slasher;

      player_talent_t leeching_poison;
      player_talent_t lethality;
      player_talent_t recuperator;
      player_talent_t alacrity;
      player_talent_t soothing_darkness;        // No implementation

      player_talent_t vigor;
      player_talent_t supercharger;
      player_talent_t subterfuge;

      player_talent_t thistle_tea_auto;
      player_talent_t thistle_tea_ability;
      player_talent_t echoing_reprimand;
      player_talent_t forced_induction;
      player_talent_t deeper_stratagem;
      player_talent_t without_a_trace;

      player_talent_t cold_blooded_killer;

      player_talent_t danger_sense;             // No implementation
      player_talent_t deep_cuts;
      player_talent_t quick_fingers;
      player_talent_t toxic_stiletto;
    } rogue;

    struct assassination_talents_t
    {
      player_talent_t deadly_poison;
      
      player_talent_t motivated_murderer;
      player_talent_t improved_poisons;
      player_talent_t path_of_blood;

      player_talent_t crimson_tempest;
      player_talent_t canny_strikes;
      player_talent_t internal_bleeding;
      player_talent_t improved_garrote;

      player_talent_t thrown_precision;
      player_talent_t seal_fate;
      player_talent_t doomblade;
      player_talent_t razor_wire;

      player_talent_t bloody_mess;
      player_talent_t deathmark;
      player_talent_t caustic_spatter;

      player_talent_t sanguine_stratagem;
      player_talent_t intent_to_kill;
      player_talent_t iron_wire;                // No implementation
      player_talent_t fatal_concoction;
      player_talent_t finish_the_job;
      player_talent_t lethal_dose;
      player_talent_t flying_daggers;
      player_talent_t secondary_poisoning;
      player_talent_t poison_bomb;

      player_talent_t systemic_failure;
      player_talent_t venomous_wounds;
      player_talent_t amplifying_poison;
      player_talent_t negotiable_contract;
      
      player_talent_t blindside;
      player_talent_t kingsbane;
      player_talent_t rapid_injection;
      player_talent_t shrouded_suffocation;
      player_talent_t avulsion;

      player_talent_t zoldyck_recipe;
      player_talent_t regicides_reward;
      player_talent_t inspiring_strike;
      player_talent_t poisoners_drive;
      player_talent_t unstable_toxin;
      player_talent_t scent_of_blood;

      player_talent_t dashing_scoundrel;
      player_talent_t dragon_tempered_blades;
      player_talent_t sudden_demise;            // Partial NYI for "execute" mechanic

      player_talent_t implacable_1;
      player_talent_t implacable_2;
      player_talent_t implacable_3;

    } assassination;

    struct outlaw_talents_t
    {
      player_talent_t opportunity;

      player_talent_t adrenaline_rush;

      player_talent_t retractable_hook;
      player_talent_t combat_potency;
      player_talent_t combat_stamina;
      player_talent_t hit_and_run;

      player_talent_t blinding_powder;
      player_talent_t precision_shot;

      player_talent_t heavy_hitter;
      player_talent_t devious_stratagem;
      player_talent_t killing_spree;
      player_talent_t fatal_flourish;
      player_talent_t quick_draw;
      player_talent_t deft_maneuvers;

      player_talent_t acrobatic_strikes;

      player_talent_t ruthlessness;
      player_talent_t loaded_dice;
      player_talent_t sleight_of_hand;
      player_talent_t thiefs_versatility;
      player_talent_t improved_between_the_eyes;

      player_talent_t audacity;
      player_talent_t improved_adrenaline_rush;
      player_talent_t dancing_steel;
      player_talent_t precise_cuts;

      player_talent_t ace_up_your_sleeve;
      player_talent_t blade_rush;

      player_talent_t summarily_dispatched;
      player_talent_t fan_the_hammer;

      player_talent_t hidden_opportunity;
      player_talent_t keep_it_rolling;
      player_talent_t better_lucky_than_good;

      player_talent_t crescendo_of_violence;
      player_talent_t preparation;
      player_talent_t fast_action;
      player_talent_t dragon_bone_dice;
      player_talent_t expert_duelist;
      player_talent_t flickering_steel;
      player_talent_t find_an_opening;
      player_talent_t heightened_rush;
      player_talent_t deadly_pursuit;
      player_talent_t menacing_rush;
      player_talent_t zero_in;

      player_talent_t gravedigger_1;
      player_talent_t gravedigger_2;
      player_talent_t gravedigger_3;

    } outlaw;

    struct subtlety_talents_t
    {
      player_talent_t find_weakness;

      player_talent_t improved_backstab;
      player_talent_t shadow_blades;
      player_talent_t improved_shuriken_storm;

      player_talent_t shot_in_the_dark;
      player_talent_t quick_decisions;
      player_talent_t ephemeral_bond;           // No implementation
      player_talent_t exhilarating_execution;   // No implementation

      player_talent_t shrouded_in_darkness;     // No implementation
      player_talent_t shadow_focus;
      player_talent_t fade_to_nothing;          // No implementation
      player_talent_t cloaked_in_shadow;        // No implementation
      player_talent_t night_terrors;            // No implementation
      player_talent_t terrifying_pace;          // No implementation

      player_talent_t gloomblade;
      player_talent_t relentless_strikes;
      player_talent_t silent_storm;

      player_talent_t premeditation;
      player_talent_t planned_execution;
      player_talent_t warning_signs;
      player_talent_t double_dance;
      player_talent_t shadowed_finishers;
      player_talent_t secret_stratagem;
      player_talent_t replicating_shadows;

      player_talent_t weaponmaster;
      player_talent_t the_first_dance;
      player_talent_t master_of_shadows;
      player_talent_t deepening_shadows;
      player_talent_t veiltouched;
      player_talent_t shuriken_tornado;

      player_talent_t perforated_veins;
      player_talent_t lingering_shadow;
      player_talent_t deeper_daggers;

      player_talent_t death_perception;
      player_talent_t dark_shadow;
      player_talent_t finality;

      player_talent_t the_rotten;
      player_talent_t shadowcraft;
      player_talent_t danse_macabre;
      player_talent_t goremaws_bite;
      player_talent_t dark_brew;

      player_talent_t potent_powder;
      player_talent_t improved_secret_technique;

      player_talent_t umbral_edge;

      player_talent_t ancient_arts_1;
      player_talent_t ancient_arts_2;
      player_talent_t ancient_arts_3;

    } subtlety;

    struct deathstalker_talents_t
    {
      player_talent_t deathstalkers_mark;

      player_talent_t clear_the_witnesses;
      player_talent_t hunt_them_down;
      player_talent_t singular_focus;

      player_talent_t corrupt_the_blood;
      player_talent_t lingering_darkness;
      player_talent_t symbolic_victory;

      player_talent_t ethereal_cloak;       // No implementation
      player_talent_t bait_and_switch;      // No implementation
      player_talent_t momentum_of_despair;
      player_talent_t follow_the_blood;
      player_talent_t shadewalker;
      player_talent_t shroud_of_night;      // No implementation

      player_talent_t precise_killer;
      player_talent_t unshakeable_drive;
      player_talent_t quietus_celeris;
      player_talent_t mass_casualty;

      player_talent_t darkest_night;

    } deathstalker;

    struct fatebound_talents_t
    {
      player_talent_t chosens_revelry;  // No implementation
      player_talent_t controlled_chaos;
      player_talent_t deal_fate;
      player_talent_t deaths_arrival;  // NYI in-game
      player_talent_t delivered_doom;
      player_talent_t destiny_defined;  // TODO: Outlaw also gets the poison proc rate the text says is for assa? Verify in-game.
      player_talent_t edge_case;
      player_talent_t fate_intertwined;
      player_talent_t hand_of_fate;
      player_talent_t inexorable_march;  // No implementation
      player_talent_t lucky_coin;
      player_talent_t mean_streak;
      player_talent_t overflowing_purse;
      player_talent_t ravenholdt_mint;
      player_talent_t rush_to_the_inevitable;
      player_talent_t sometimes_lucky;
      player_talent_t tempted_fate;  // TODO: Defensive

    } fatebound;

    struct trickster_talents_t
    {
      player_talent_t unseen_blade;

      player_talent_t surprising_strikes; 
      player_talent_t smoke;              // No implementation
      player_talent_t mirrors;            // No implementation
      player_talent_t flawless_form;

      player_talent_t so_tricky;          // No implementation
      player_talent_t dont_be_suspicious;
      player_talent_t devious_distractions;
      player_talent_t thousand_cuts;
      player_talent_t flickerstrike;      // TODO: Add time-based trigger opt

      player_talent_t disorienting_strikes;
      player_talent_t cloud_cover;
      player_talent_t no_scruples;
      player_talent_t nimble_flurry;

      player_talent_t clever_combatant;
      player_talent_t flashing_steel;
      player_talent_t hoodwink;

      player_talent_t coup_de_grace;

    } trickster;

  } talent;

  // Masteries
  struct masteries_t
  {
    // Assassination
    const spell_data_t* potent_assassin;
    // Outlaw
    const spell_data_t* main_gauche;
    const spell_data_t* main_gauche_attack;
    // Subtlety
    const spell_data_t* executioner;
  } mastery;

  // BracketSim legacy compatibility: Battle for Azeroth Azerite traits. These
  // powers are still in the live DBC but upstream dropped their class hooks
  // after Battle for Azeroth, so they are restored here.
  struct azerite_powers_t
  {
    // Assassination
    azerite_power_t double_dose;
    azerite_power_t echoing_blades;
    azerite_power_t nothing_personal;
    azerite_power_t scent_of_blood;
    azerite_power_t shrouded_suffocation;
    azerite_power_t twist_the_knife;

    // Outlaw
    azerite_power_t ace_up_your_sleeve;
    azerite_power_t brigands_blitz;
    azerite_power_t deadshot;
    azerite_power_t keep_your_wits_about_you;
    azerite_power_t paradise_lost;
    azerite_power_t snake_eyes;

    // Subtlety
    azerite_power_t blade_in_the_shadows;
    azerite_power_t inevitability;
    azerite_power_t nights_vengeance;
    azerite_power_t perforate;
    azerite_power_t replicating_shadows;
    azerite_power_t the_first_dance;
  } azerite;

  // Legendary effects
  struct legendary_t
  {
    bool master_assassins_mark = false;
    bool tiny_toxic_blade = false;
    bool essence_of_bloodfang = false;
    bool invigorating_shadowdust = false;
    bool zoldyck_insignia = false;
    bool duskwalkers_patch = false;
    bool greenskins_wickers = false;
    bool guile_charm = false;
    bool celerity = false;
    bool concealed_blunderbuss = false;
    int guile_charm_counter = 0;
    double duskwalkers_patch_counter = 0.0;

    // Second wave of Shadowlands runeforges. Dashing Scoundrel, Doomblade and
    // Finality share a name with a current talent, so those carry a legacy_
    // prefix on their buffs and both sources can be active at once.
    bool akaaris_soul_fragment = false;
    bool dashing_scoundrel = false;
    bool deathly_shadows = false;
    bool doomblade = false;
    bool finality = false;
    bool resounding_clarity = false;

    // These three ride a covenant ability, so they only do anything when the
    // matching covenant is chosen as well.
    bool obedience = false;
    bool toxic_onslaught = false;
    bool deathspike = false;
  } legendary;

  // Procs
  struct procs_t
  {
    // Shared
    proc_t* invigorating_shadowdust;
    proc_t* duskwalkers_patch;
    proc_t* supercharger_wasted;

    // Assassination
    proc_t* amplifying_poison_consumed;
    proc_t* rapid_injection_applied;

    // Subtlety
    proc_t* weaponmaster;

    // Hero
    proc_t* controlled_chaos;

    // BracketSim legacy compatibility: Count the Odds (conduit 244). A roll
    // that lands when all four Roll the Bones buffs are already up gives
    // nothing, and counting those separately is the only way to tell a
    // conduit that is not proccing from one that has nowhere to put its proc.
    proc_t* legacy_count_the_odds;
    proc_t* legacy_count_the_odds_capped;

  } procs;

  // Set Bonus effects
  struct set_bonuses_t
  {
    const spell_data_t* mid1_assassination_2pc;
    const spell_data_t* mid1_assassination_4pc;
    const spell_data_t* mid1_outlaw_2pc;
    const spell_data_t* mid1_outlaw_4pc;
    const spell_data_t* mid1_subtlety_2pc;
    const spell_data_t* mid1_subtlety_4pc;

    const spell_data_t* mid2_assassination_2pc;
    const spell_data_t* mid2_assassination_4pc;
    const spell_data_t* mid2_outlaw_2pc;
    const spell_data_t* mid2_outlaw_4pc;
    const spell_data_t* mid2_subtlety_2pc;
    const spell_data_t* mid2_subtlety_4pc;

    const spell_data_t* mid3_assassination_2pc;
    const spell_data_t* mid3_assassination_4pc;
    const spell_data_t* mid3_outlaw_2pc;
    const spell_data_t* mid3_outlaw_4pc;
    const spell_data_t* mid3_subtlety_2pc;
    const spell_data_t* mid3_subtlety_4pc;
  } set_bonuses;

  // Options
  struct rogue_options_t
  {
    int fixed_rtb = 0;
    std::vector<double> fixed_rtb_odds;
    int initial_combo_points = 0;
    int initial_shadow_techniques = -1;
    int initial_supercharged_cp = 0;
    bool rogue_ready_trigger = true;
    bool priority_rotation = false;
    double the_first_dance_trigger_rate = 0.75;
    bool legacy_shadowlands_enabled = true;
    // Whether a modern talent suppresses the Shadowlands legendary it was
    // derived from. This pairing never existed in-game - the talents came
    // later - so there is no live behaviour to copy and this is a modelling
    // choice, not a measured fact. Defaults to overriding, which matches how
    // WoW resolves a talent that duplicates a covenant ability and is the
    // conservative option, since stacking would inflate results.
    bool legacy_talent_overrides_legendary = true;
  } options;

  // BracketSim legacy compatibility: Shadowlands covenant abilities. Midnight
  // has no covenant DBC, but every covenant spell still resolves, so they are
  // looked up by id and gated on the chosen covenant.
  // BracketSim legacy compatibility: Shadowlands conduits, as id:rank pairs.
  legacy_conduit::set_t legacy_conduits;

  // BracketSim legacy compatibility: Edge of Night (186398), Sylvanas' dagger - Banshee's Blight.
  // Ported from upstream SimulationCraft's shadowlands branch (sc_rogue.cpp, banshees_blight_t), 26 Sep.
  struct legacy_banshees_blight_t
  {
    const spell_data_t* driver = spell_data_t::nil();
    double damage = 0.0;       // driver effect 1 at each dagger's item level, summed over both hands
    action_t* strike = nullptr; // 358126, once per stack on the finisher's target
  } legacy_banshees_blight;

  struct legacy_covenant_t
  {
    std::string chosen = "none";
    const spell_data_t* echoing_reprimand = spell_data_t::not_found();
    const spell_data_t* flagellation = spell_data_t::not_found();
    const spell_data_t* flagellation_lash = spell_data_t::not_found();
    const spell_data_t* serrated_bone_spike = spell_data_t::not_found();
    const spell_data_t* serrated_bone_spike_dot = spell_data_t::not_found();
    const spell_data_t* sepsis = spell_data_t::not_found();
    const spell_data_t* sepsis_burst = spell_data_t::not_found();
  } legacy_covenant;

  // Legacy Azerite: Replicating Shadows spreads Rupture out from the last one
  // the player applied by hand. Combat state, cleared every iteration.
  player_t* legacy_last_rupture_target = nullptr;

  // BracketSim (1 Nov 2026): Ashtongue Talisman of Lethality (32492) - "20% chance per combo point for your finishing moves to
  // grant $40461s1 critical strike for $40461d" (40460 / Exploit Weakness 40461, amount scaled by the item's level).
  buff_t* bracketsim_exploit_weakness = nullptr;

  rogue_t( sim_t* sim, util::string_view name, race_e r = RACE_NIGHT_ELF ) :
    player_t( sim, ROGUE, name, r ),
    rogue_ready_trigger_threshold( 25 ),
    waiting_for_stance_delay_ready_event( false ),
    venomous_wounds_accumulator( 0 ),
    shadow_techniques_counter( 0 ),
    deathstalkers_mark_debuff( nullptr ),
    auto_attack( nullptr ), melee_main_hand( nullptr ), melee_off_hand( nullptr ),
    restealth_allowed( false ),
    buffs( buffs_t() ),
    cooldowns( cooldowns_t() ),
    gains( gains_t() ),
    spell( spells_t() ),
    spec( spec_t() ),
    talent( talents_t() ),
    mastery( masteries_t() ),
    legendary( legendary_t() ),
    procs( procs_t() ),
    set_bonuses( set_bonuses_t() ),
    options( rogue_options_t() )
  {
    // Cooldowns
    cooldowns.stealth                   = get_cooldown( "stealth" );

    cooldowns.adrenaline_rush           = get_cooldown( "adrenaline_rush" );
    cooldowns.between_the_eyes          = get_cooldown( "between_the_eyes" );
    cooldowns.blade_flurry              = get_cooldown( "blade_flurry" );
    cooldowns.blade_rush                = get_cooldown( "blade_rush" );
    cooldowns.blind                     = get_cooldown( "blind" );
    cooldowns.cloak_of_shadows          = get_cooldown( "cloak_of_shadows" );
    cooldowns.deathmark                 = get_cooldown( "deathmark" );
    cooldowns.dance_macabre_icd         = get_cooldown( "dance_macabre_icd" );
    cooldowns.evasion                   = get_cooldown( "evasion" );
    cooldowns.feint                     = get_cooldown( "feint" );
    cooldowns.garrote                   = get_cooldown( "garrote" );
    cooldowns.goremaws_bite             = get_cooldown( "goremaws_bite" );
    cooldowns.gouge                     = get_cooldown( "gouge" );
    cooldowns.grappling_hook            = get_cooldown( "grappling_hook" );
    cooldowns.keep_it_rolling           = get_cooldown( "keep_it_rolling" );
    cooldowns.killing_spree             = get_cooldown( "killing_spree" );
    cooldowns.kingsbane                 = get_cooldown( "kingsbane" );
    cooldowns.roll_the_bones            = get_cooldown( "roll_the_bones" );
    cooldowns.secret_technique          = get_cooldown( "secret_technique" );
    cooldowns.shadow_blades             = get_cooldown( "shadow_blades" );
    cooldowns.shadow_dance              = get_cooldown( "shadow_dance" );
    cooldowns.shadow_techniques_icd     = get_cooldown( "shadow_techniques_icd" );
    cooldowns.shadowstep                = get_cooldown( "shadowstep" );
    cooldowns.shiv                      = get_cooldown( "shiv" );
    cooldowns.sprint                    = get_cooldown( "sprint" );   
    cooldowns.thistle_tea               = get_cooldown( "thistle_tea" );
    cooldowns.unseen_blade_icd          = get_cooldown( "unseen_blade_icd" );
    cooldowns.vanish                    = get_cooldown( "vanish" );

    cooldowns.cloud_cover               = get_target_specific_cooldown( "cloud_cover" );
    cooldowns.weaponmaster              = get_target_specific_cooldown( "weaponmaster" );

    resource_regeneration = regen_type::DYNAMIC;
    regen_caches[CACHE_HASTE] = true;
    regen_caches[CACHE_ATTACK_HASTE] = true;
  }

  // Character Definition
  void        init_spells() override;
  void        init_base_stats() override;
  void        init_talents() override;
  void        init_gains() override;
  void        init_procs() override;
  void        init_scaling() override;
  void        init_resources( bool force ) override;
  void        init_items() override;
  void        init_special_effects() override;
  void        init_finished() override;
  void        create_buffs() override;
  void        create_options() override;
  void        copy_from( player_t* source ) override;
  std::string create_profile( save_e stype ) override;
  void        init_action_list() override;
  void        init_blizzard_action_list() override;
  std::vector<std::string> action_names_from_spell_id( unsigned int spell_id ) const override;
  parsed_assisted_combat_rule_t parse_assisted_combat_rule( const assisted_combat_rule_data_t& rule,
                                                            const assisted_combat_step_data_t& step ) const override;
  void        reset() override;
  void        activate() override;
  void        arise() override;
  void        combat_begin() override;
  timespan_t  available() const override;
  action_t*   create_action( util::string_view name, util::string_view options ) override;
  std::unique_ptr<expr_t> create_action_expression( action_t& action, std::string_view name_str ) override;
  std::unique_ptr<expr_t> create_expression( util::string_view name_str ) override;
  std::unique_ptr<expr_t> create_resource_expression( util::string_view name ) override;
  void        regen( timespan_t periodicity ) override;
  resource_e  primary_resource() const override { return RESOURCE_ENERGY; }
  role_e      primary_role() const override  { return ROLE_ATTACK; }
  stat_e      convert_hybrid_stat( stat_e s ) const override;

  // Default consumables
  std::string default_potion() const override;
  std::string default_flask() const override;
  std::string default_food() const override;
  std::string default_rune() const override;
  std::string default_temporary_enchant() const override;

  double    composite_attribute_multiplier( attribute_e attr ) const override;
  double    composite_melee_auto_attack_speed() const override;
  double    composite_melee_haste() const override;
  double    composite_melee_crit_chance() const override;
  double    composite_spell_crit_chance() const override;
  double    composite_spell_haste() const override;
  double    composite_damage_versatility() const override;
  double    composite_heal_versatility() const override;
  double    composite_leech() const override;
  double    matching_gear_multiplier( attribute_e attr ) const override;
  double    composite_player_multiplier( school_e school ) const override;
  double    composite_player_pet_damage_multiplier( const action_state_t*, bool ) const override;
  double    composite_player_target_multiplier( player_t* target, school_e school ) const override;
  double    composite_player_target_crit_chance( player_t* target ) const override;
  double    composite_player_target_armor( player_t* target ) const override;
  double    resource_regen_per_second( resource_e ) const override;
  double    non_stacking_movement_modifier() const override;
  double    stacking_movement_modifier() const override;
  void      invalidate_cache( cache_e ) override;

  void break_stealth();
  // BracketSim legacy compatibility: Vision of Perfection.
  void vision_of_perfection_proc() override;
  void cancel_auto_attacks() override;
  void do_exsanguinate( dot_t* dot, double coeff );

  void trigger_venomous_wounds_death( player_t* ); // On-death trigger for Venomous Wounds energy replenish
  // BracketSim legacy compatibility: charge N combo points from a legacy
  // source, reusing Midnight's Supercharger buffs.
  void trigger_legacy_animacharge( int count );

  double consume_cp_max() const
  {
    return COMBO_POINT_MAX + as<double>( talent.rogue.deeper_stratagem->effectN( 2 ).base_value() +
                                         talent.assassination.sanguine_stratagem->effectN( 2 ).base_value() +
                                         talent.outlaw.devious_stratagem->effectN( 2 ).base_value() +
                                         talent.subtlety.secret_stratagem->effectN( 2 ).base_value() );
  }

  double current_cp( bool /* react */ = false ) const
  {
    return resources.current[ RESOURCE_COMBO_POINT ];
  }

  // 25 Nov 2026: independent of Midnight's Supercharger talent (its own slots come from its own triggers); gating on
  // the talent left every Shadowlands charge unspent on a rogue who takes it (60 Outlaw).
  buff_t* legacy_echoing_reprimand_matches( double cp ) const
  {
    for ( buff_t* b : buffs.legacy_echoing_reprimand )
      if ( b->check() && b->check_value() == cp )
        return b;
    return nullptr;
  }

  // Current number of effective combo points, considering Supercharger and Escalating Blade
  double current_effective_cp( bool use_supercharger = true, bool react = false ) const
  {
    double current_cp = std::min( this->current_cp( react ), consume_cp_max() );

    // BracketSim legacy (25 Nov 2026 audit #48): an Echoing Reprimand buff for exactly these points makes them 7.
    if ( use_supercharger && current_cp > 0 && legacy_echoing_reprimand_matches( current_cp ) )
      return legacy_covenant.echoing_reprimand->effectN( 2 ).base_value() > 0
                 ? legacy_covenant.echoing_reprimand->effectN( 2 ).base_value() : 7.0;

    if ( use_supercharger && current_cp > 0 )
    {
      if ( range::any_of( buffs.supercharger, []( const buff_t* buff ) { return buff->check(); } ) )
      {
        // BracketSim legacy compatibility: read the bonus off the Supercharger
        // SPELL rather than the talent entry, so it is still correct for a
        // rogue who charged the point with legacy Echoing Reprimand and never
        // took the talent - where the talent entry reads zero.
        double bonus = talent.rogue.supercharger->ok()
                           ? talent.rogue.supercharger->effectN( 2 ).base_value()
                           : find_spell( 470347 )->effectN( 2 ).base_value();
        current_cp += bonus + talent.rogue.forced_induction->effectN( 1 ).base_value();
      }
    }

    return current_cp;
  }

  // Extra attack proc chance for Outlaw mechanics (Sinister Strike, Audacity, Hidden Opportunity)
  double extra_attack_proc_chance() const
  {
    double proc_chance = talent.outlaw.opportunity->effectN( 1 ).percent();
    if ( buffs.roll_the_bones->check() )
      proc_chance += spec.jackpot->effectN( 1 ).percent();
    return proc_chance;
  }

  target_specific_t<rogue_td_t> target_data;

  const rogue_td_t* find_target_data( const player_t* target ) const override
  {
    return target_data[ target ];
  }

  rogue_td_t* get_target_data( player_t* target ) const override
  {
    rogue_td_t*& td = target_data[ target ];
    if ( ! td )
    {
      td = new rogue_td_t( target, const_cast<rogue_t*>(this) );
    }
    return td;
  }

  static actions::rogue_attack_t* cast_attack( action_t* action )
  { return debug_cast<actions::rogue_attack_t*>( action ); }

  static const actions::rogue_attack_t* cast_attack( const action_t* action )
  { return debug_cast<const actions::rogue_attack_t*>( action ); }

  void swap_weapon( weapon_slot_e slot, current_weapon_e to_weapon, bool in_combat = true );
  bool stealthed( uint32_t stealth_mask = STEALTH_ALL, bool check_lag = false ) const;

  // Secondary Action Tracking
private:
  std::vector<action_t*> background_actions;

public:
  template <typename T, typename... Ts>
  T* find_background_action( util::string_view n = {} )
  {
    T* found_action = nullptr;
    for ( auto action : background_actions )
    {
      found_action = dynamic_cast<T*>( action );
      if ( found_action )
      {
        if ( n.empty() || found_action->name_str == n )
          break;
        else
          found_action = nullptr;
      }
    }
    return found_action;
  }

  template <typename T, typename... Ts>
  T* get_background_action( util::string_view n, Ts&&... args )
  {
    auto it = range::find( background_actions, n, &action_t::name_str );
    if ( it != background_actions.cend() )
    {
      return dynamic_cast<T*>( *it );
    }

    auto action = new T( n, this, std::forward<Ts>( args )... );
    action->background = true;
    background_actions.push_back( action );
    return action;
  }

  // Secondary Action Trigger Tracking
private:
  std::vector<action_t*> secondary_trigger_actions;

public:
  template <typename T, typename... Ts>
  T* find_secondary_trigger_action( secondary_trigger source, util::string_view n = {} )
  {
    T* found_action = nullptr;
    for ( auto action : secondary_trigger_actions )
    {
      found_action = dynamic_cast<T*>( action );
      if ( found_action )
      {
        if ( found_action->secondary_trigger_type == source && ( n.empty() || found_action->name_str == n ) )
          break;
        else
          found_action = nullptr;
      }
    }
    return found_action;
  }

  template <typename T, typename... Ts>
  T* get_secondary_trigger_action( secondary_trigger source, util::string_view n, Ts&&... args )
  {
    T* found_action = find_secondary_trigger_action<T>( source, n );
    if ( !found_action )
    {
      // Actions will follow form of foo_t( util::string_view name, rogue_t* p, ... )
      found_action = new T( n, this, std::forward<Ts>( args )... );
      found_action->background = found_action->dual = true;
      found_action->repeating = false;
      found_action->secondary_trigger_type = source;
      secondary_trigger_actions.push_back( found_action );
    }
    return found_action;
  }
};

namespace actions { // namespace actions

// ==========================================================================
// Secondary Action Triggers
// ==========================================================================

template<typename Base>
struct secondary_action_trigger_t : public event_t
{
  Base* action;
  action_state_t* state;
  player_t* target;
  int cp;

  secondary_action_trigger_t( action_state_t* s, timespan_t delay = timespan_t::zero() ) :
    event_t( *s -> action -> sim, delay ), action( dynamic_cast<Base*>( s->action ) ), state( s ), target( nullptr ), cp( 0 )
  {}

  secondary_action_trigger_t( player_t* target, Base* action, int cp, timespan_t delay = timespan_t::zero() ) :
    event_t( *action -> sim, delay ), action( action ), state( nullptr ), target( target ), cp( cp )
  {}

  const char* name() const override
  { return "secondary_action_trigger"; }

  void execute() override
  {
    assert( action->is_secondary_action() );

    player_t* action_target = state ? state->target : target;

    // Ensure target is still available and did not demise during delay.
    if ( !action_target || action_target->is_sleeping() )
      return;

    action->set_target( action_target );

    assert( !action->pre_execute_state );

    // No state, construct one and grab combo points from the event instead of current CP amount.
    if ( !state )
    {
      // Set pre_execute_state prior to snapshot so CP is available in composite functions
      action->pre_execute_state = action->get_state();
      action->pre_execute_state->target = action_target;
      action->cast_state( action->pre_execute_state )->set_combo_points( cp, cp );
      
      // Calling snapshot_internal, snapshot_state would overwrite CP.
      action->snapshot_internal( action->pre_execute_state, action->snapshot_flags,
                                 action->amount_type( action->pre_execute_state ) );
    }
    else
    {
      action->pre_execute_state = state;
    }
    
    action->execute();
    state = nullptr;
  }

  ~secondary_action_trigger_t() override
  { if ( state ) action_state_t::release( state ); }
};

// ==========================================================================
// Rogue Action State
// ==========================================================================

template<typename T_ACTION>
struct rogue_action_state_t : public action_state_t
{
private:
  T_ACTION* action;
  int base_cp;
  int total_cp;
  double exsanguinated_rate;
  bool exsanguinated;

public:
  rogue_action_state_t( action_t* action, player_t* target ) :
    action_state_t( action, target ),
    action( dynamic_cast<T_ACTION*>( action ) ),
    base_cp( 0 ), total_cp( 0 ), exsanguinated_rate( 1.0 ), exsanguinated( false )
  {}

  void initialize() override
  {
    action_state_t::initialize();
    base_cp = 0;
    total_cp = 0;
    exsanguinated_rate = 1.0;
    exsanguinated = false;
  }

  std::ostringstream& debug_str( std::ostringstream& s ) override
  {
    action_state_t::debug_str( s ) << " base_cp=" << base_cp << " total_cp=" << total_cp << " exsanguinated_rate=" << exsanguinated_rate;
    return s;
  }

  void copy_state( const action_state_t* s, bool copy_exsang )
  {
    action_state_t::copy_state( s );
    const rogue_action_state_t* rs = debug_cast<const rogue_action_state_t*>( s );
    base_cp = rs->base_cp;
    total_cp = rs->total_cp;
    if ( copy_exsang )
    {
      exsanguinated_rate = rs->exsanguinated_rate;
      exsanguinated = rs->exsanguinated;
    }
    else
    {
      exsanguinated_rate = 1.0;
      exsanguinated = false;
    }
  }

  void copy_state( const action_state_t* s ) override
  {
    // Default copy behavior to not copy Exsanguianted DoT state
    this->copy_state( s, false );
  }

  T_ACTION* get_action() const
  {
    return action;
  }

  void set_combo_points( int base_cp, int total_cp )
  {
    this->base_cp = base_cp;
    this->total_cp = total_cp;
  }

  int get_combo_points( bool base_only = false ) const
  {
    if ( base_only )
      return base_cp;

    return total_cp;
  }

  void set_exsanguinated_rate( double rate )
  {
    exsanguinated_rate = rate;
    exsanguinated = true;
  }

  double get_exsanguinated_rate() const
  {
    return exsanguinated_rate;
  }

  double is_exsanguinated() const
  {
    return exsanguinated;
  }

  void clear_exsanguinated()
  {
    exsanguinated_rate = 1.0;
    exsanguinated = false;
  }
};

// ==========================================================================
// Rogue Action Template
// ==========================================================================

template <typename Base>
class rogue_action_t : public Base
{
protected:
  /// typedef for rogue_action_t<action_base_t>
  using base_t = rogue_action_t<Base>;

private:
  /// typedef for the templated action type, eg. spell_t, attack_t, heal_t
  using ab = Base;
  bool _requires_stealth;
  bool _breaks_stealth;

public:
  // Secondary triggered ability, due to Weaponmaster talent or Death from Above. Secondary
  // triggered abilities cost no resources or incur cooldowns.
  secondary_trigger secondary_trigger_type;

  proc_t* supercharged_cp_proc;
  proc_t* cold_blood_consumed_proc;
  proc_t* unshakeable_drive_consumed_proc;

  // Affect flags for various dynamic effects
  struct damage_affect_data
  {
    bool direct = false;
    double direct_percent = 0.0;
    bool periodic = false;
    double periodic_percent = 0.0;
  };
  struct
  {
    bool adrenaline_rush_gcd = false;
    bool audacity = false;              // Stance Mask
    bool blindside = false;             // Stance Mask
    bool cold_blood = false;
    bool dark_shadow = false;
    bool dark_shadow_additional = false;
    bool darkest_night = false;         // Damage
    bool darkest_night_crit = false;    // Crit%
    bool dashing_scoundrel = false;
    bool deadly_pursuit = false;        // Cooldown Reduction
    bool delivered_doom = false;
    bool death_perception_find_weakness = false;
    bool death_perception_shadow_dance = false;
    bool death_perception_shadow_blades = false;
    bool deathmark = false;
    bool dragon_tempered_blades = false;
    bool fazed_damage = false;
    bool fazed_crit_chance = false;
    bool fazed_crit_damage = false;
    bool improved_ambush = false;
    bool master_assassins_mark = false;
    bool legacy_zoldyck_insignia = false;
    bool lethal_dose = false;
    bool maim_mangle = false;           // Renamed Systemic Failure for DF talent
    bool menacing_rush = false;
    bool menacing_rush_label = false;
    bool momentum_of_despair = false;   // Crit Damage Multiplier
    bool perforated_veins = false;
    bool planned_execution = false;     // Crit Damage Multiplier
    bool relentless_strikes = false;    // Trigger
    bool roll_the_bones_cp = false;
    bool ruthlessness = false;          // Trigger
    bool shadow_blades_cp = false;
    bool summarily_dispatched = false;
    bool unshakeable_drive_2 = false;
    bool zoldyck_insignia = false;

    bool residual_shadow_multiplier = false; // Scripted residual modifiers for Subtlety

    bool mid1_assassination_4pc = false;
    bool mid1_subtlety_2pc = false;

    bool mid2_assassination_4pc = false;
    bool mid2_outlaw_4pc = false;

    damage_affect_data follow_the_blood;
    damage_affect_data lingering_shadow;
    damage_affect_data mastery_executioner;
    damage_affect_data mastery_potent_assassin;
  } affected_by;

  std::vector<damage_buff_t*> direct_damage_buffs;
  std::vector<damage_buff_t*> periodic_damage_buffs;
  std::vector<damage_buff_t*> auto_attack_damage_buffs;
  std::vector<damage_buff_t*> crit_chance_buffs;
  
  struct consume_buff_t
  {
    buff_t* buff = nullptr;
    proc_t* proc = nullptr;
    timespan_t delay = timespan_t::zero();
    bool on_background = false;
    bool decrement = false;
  };
  std::vector<consume_buff_t> consume_buffs;

  // Init =====================================================================

  rogue_action_t( util::string_view n, rogue_t* p, const spell_data_t* s = spell_data_t::nil(),
                  util::string_view options = {} )
    : ab( n, p, s ),
    _requires_stealth( false ),
    _breaks_stealth( true ),
    secondary_trigger_type( secondary_trigger::NONE ),
    supercharged_cp_proc( nullptr ),
    cold_blood_consumed_proc( nullptr ),
    unshakeable_drive_consumed_proc( nullptr )
  {
    ab::parse_options( options );
    parse_spell_data( s );

    // rogue_t sets base and min GCD to 1s by default and action_t sets 1s gcd attacks to non-hasted regardless of
    // ability flags. There should no longer be a need to explicitly enforced non-hasted GCDs.
    // ab::gcd_type = gcd_haste_type::NONE;

    // Dynamically affected flags
    // Special things like CP, Energy, Crit, etc.
    affected_by.improved_ambush = ab::data().affected_by( p->talent.rogue.improved_ambush->effectN( 1 ) );

    if ( p->legendary.master_assassins_mark )
    {
      affected_by.master_assassins_mark = ab::data().affected_by( p->find_spell( 340094 )->effectN( 1 ) );
    }

    // Zoldyck Recipe is the modern talent derived from this runeforge. Whether
    // the two stack is a modelling choice - see
    // options.legacy_talent_overrides_legendary - because no live character
    // ever had both. Azerite traits, by contrast, always stack with their
    // modern equivalents.
    if ( p->legendary.zoldyck_insignia &&
         !( p->options.legacy_talent_overrides_legendary &&
            p->talent.assassination.zoldyck_recipe->ok() ) )
    {
      // Not in spell data, exactly as for the modern Zoldyck Recipe talent:
      // the Potent Assassin mastery whitelist is the closest match to the
      // "Poisons and Bleeds" wording, and is what historical SimulationCraft
      // used for this runeforge.
      affected_by.legacy_zoldyck_insignia =
        ab::data().affected_by( p->mastery.potent_assassin->effectN( 1 ) ) ||
        ab::data().affected_by( p->mastery.potent_assassin->effectN( 2 ) ) ||
        ab::data().affected_by_label( p->mastery.potent_assassin->effectN( 3 ) ) ||
        ab::data().affected_by_label( p->mastery.potent_assassin->effectN( 4 ) );
    }

    // Hero Talents
    if ( p->talent.deathstalker.momentum_of_despair->ok() )
    {
      affected_by.momentum_of_despair = ab::data().affected_by( p->spell.momentum_of_despair_buff->effectN( 2 ) );
    }

    if ( p->talent.deathstalker.unshakeable_drive->ok() )
    {
      affected_by.unshakeable_drive_2 = ab::data().affected_by( p->spell.unshakeable_drive_buff->effectN( 2 ) );
    }

    if ( p->talent.trickster.unseen_blade->ok() )
    {
      affected_by.fazed_damage = ab::data().affected_by( p->spell.fazed_debuff->effectN( 1 ) );
      affected_by.fazed_crit_damage = ab::data().affected_by( p->spell.fazed_debuff->effectN( 4 ) );
      affected_by.fazed_crit_chance = ab::data().affected_by( p->spell.fazed_debuff->effectN( 5 ) );
    }
    
    // Assassination
    affected_by.blindside = ab::data().affected_by( p->spec.blindside_buff->effectN( 1 ) );

    if ( p->talent.assassination.systemic_failure->ok() )
    {
      affected_by.maim_mangle = ab::data().affected_by( p->spec.garrote->effectN( 4 ) );
    }

    if ( p->talent.assassination.dashing_scoundrel->ok() )
    {
      affected_by.dashing_scoundrel = ab::data().affected_by( p->spec.envenom->effectN( 5 ) );
    }

    if ( p->talent.assassination.zoldyck_recipe->ok() )
    {
      // Not in spell data. Using the mastery whitelist as a baseline, most seem to apply
      affected_by.zoldyck_insignia = ab::data().affected_by( p->mastery.potent_assassin->effectN( 1 ) ) ||
                                     ab::data().affected_by( p->mastery.potent_assassin->effectN( 2 ) ) ||
                                     ab::data().affected_by_label( p->mastery.potent_assassin->effectN( 3 ) ) ||
                                     ab::data().affected_by_label( p->mastery.potent_assassin->effectN( 4 ) );
    }

    if ( p->talent.assassination.lethal_dose->ok() )
    {
      // Not in spell data. Using the mastery whitelist as a baseline, most seem to apply
      affected_by.lethal_dose = ab::data().affected_by( p->mastery.potent_assassin->effectN( 1 ) ) ||
                                ab::data().affected_by( p->mastery.potent_assassin->effectN( 2 ) );
    }

    if ( p->talent.assassination.deathmark->ok() )
    {
      affected_by.deathmark = ab::data().affected_by( p->talent.assassination.deathmark->effectN( 2 ) );
    }

    if ( p->talent.assassination.dragon_tempered_blades->ok() )
    {
      affected_by.dragon_tempered_blades = ab::data().affected_by( p->talent.assassination.dragon_tempered_blades->effectN( 2 ) );
    }

    // Outlaw
    affected_by.adrenaline_rush_gcd = ab::data().affected_by( p->talent.outlaw.adrenaline_rush->effectN( 3 ) );

    affected_by.audacity = ab::data().affected_by( p->spec.audacity_buff->effectN( 1 ) );

    affected_by.roll_the_bones_cp = ab::data().affected_by( p->spec.jackpot->effectN( 2 ) );

    affected_by.summarily_dispatched = ab::data().affected_by( p->talent.outlaw.summarily_dispatched->effectN( 2 ) );

    affected_by.deadly_pursuit = ab::data().affected_by( p->spec.deadly_pursuit_cdr_buff->effectN( 2 ) );

    if ( p->talent.outlaw.menacing_rush->ok() )
    {
      affected_by.menacing_rush = ab::data().affected_by( p->talent.outlaw.adrenaline_rush->effectN( 4 ) );
      affected_by.menacing_rush_label = ab::data().affected_by_label( p->talent.outlaw.adrenaline_rush->effectN( 5 ) );
    }

    // Subtlety
    affected_by.shadow_blades_cp = ( ab::data().affected_by( p->talent.subtlety.shadow_blades->effectN( 2 ) ) ||
                                     ab::data().affected_by( p->talent.subtlety.shadow_blades->effectN( 3 ) ) ||
                                     ab::data().affected_by_label( p->talent.subtlety.shadow_blades->effectN( 4 ) ) );

    if ( p->talent.subtlety.dark_shadow->ok() )
    {
      affected_by.dark_shadow = ab::data().affected_by( p->spec.shadow_dance->effectN( 5 ) );
      affected_by.dark_shadow_additional = ab::data().affected_by( p->spec.shadow_dance->effectN( 4 ) );
    }

    if ( p->talent.subtlety.death_perception->ok() )
    {
      affected_by.death_perception_find_weakness = ab::data().affected_by( p->spec.find_weakness_buff->effectN( 2 ) );
      affected_by.death_perception_shadow_blades = ab::data().affected_by( p->talent.subtlety.shadow_blades->effectN( 5 ) );
      affected_by.death_perception_shadow_dance = ab::data().affected_by( p->spec.shadow_dance->effectN( 2 ) );
    }

    if ( p->talent.subtlety.lingering_shadow->ok() )
    {
      affected_by.lingering_shadow.direct_percent = 1.0;
    }

    if ( p->talent.subtlety.planned_execution->ok() )
    {
      affected_by.planned_execution = ab::data().affected_by( p->spec.shadow_dance->effectN( 9 ) );
    }

    if ( p->talent.subtlety.perforated_veins->ok() )
    {
      affected_by.perforated_veins = ab::data().affected_by( p->spec.find_weakness_buff->effectN( 3 ) );
    }

    // Auto-parsing for damage affecting dynamic flags, this reads IF direct/periodic dmg is affected and stores by how much.
    // Still requires manual impl below but removes need to hardcode effect numbers.
    parse_damage_affecting_spell( p->mastery.executioner, affected_by.mastery_executioner );
    parse_damage_affecting_spell( p->mastery.potent_assassin, affected_by.mastery_potent_assassin );

    if ( p->set_bonuses.mid1_subtlety_2pc->ok() )
    {
      affected_by.mid1_subtlety_2pc = consumes_combo_points();
    }

    if ( p->set_bonuses.mid2_assassination_4pc->ok() )
    {
      affected_by.mid2_assassination_4pc = ab::data().affected_by( p->talent.assassination.deadly_poison->effectN( 1 ).trigger()->effectN( 2 ) );
    }

    if ( p->set_bonuses.mid2_outlaw_4pc->ok() )
    {
      affected_by.mid2_outlaw_4pc = ab::data().affected_by( p->spec.mid2_outlaw_4pc_buff->effectN( 1 ) );
    }
  }

  void init() override
  {
    ab::init();
    
    if ( consumes_supercharger() )
    {
      supercharged_cp_proc = p()->get_proc( "Supercharger " + ab::name_str );
    }

    if ( p()->buffs.cold_blood->is_affecting( &ab::data() ) )
    {
      cold_blood_consumed_proc = p()->get_proc( "Cold Blood " + ab::name_str );
    }

    if ( p()->buffs.unshakeable_drive->is_affecting( &ab::data() ) || affected_by.unshakeable_drive_2 )
    {
      unshakeable_drive_consumed_proc = p()->get_proc( "Unshakeable Drive " + ab::name_str );
    }

    if ( !is_secondary_action() && shadow_clone_attack() )
    {
      ab::add_child( shadow_clone_attack() );
    }

    if ( affected_by.deadly_pursuit && ab::cooldown && ab::cooldown->action == this )
    {
      if ( !range::contains( p()->deadly_pursuit_cooldowns, ab::cooldown ) )
      {
        p()->deadly_pursuit_cooldowns.emplace_back( ab::cooldown );
      }
    }

    auto register_damage_buff = [ this ]( damage_buff_t* buff ) {
      if ( buff->is_affecting_direct( ab::s_data ) )
        direct_damage_buffs.push_back( buff );

      if ( buff->is_affecting_periodic( ab::s_data ) )
        periodic_damage_buffs.push_back( buff );

      if ( ab::repeating && !ab::special && !ab::s_data->ok() && buff->auto_attack_mod.multiplier != 1.0 )
        auto_attack_damage_buffs.push_back( buff );

      if ( buff->is_affecting_crit_chance( ab::s_data ) )
        crit_chance_buffs.push_back( buff );
    };

    direct_damage_buffs.clear();
    periodic_damage_buffs.clear();
    auto_attack_damage_buffs.clear();
    crit_chance_buffs.clear();

    // BracketSim legacy compatibility: second wave of Shadowlands runeforges.
    // (The Deeper Daggers conduit is a player Shadow multiplier now - see
    // rogue_t::composite_player_multiplier, audit 3 C1.)
    register_damage_buff( debug_cast<damage_buff_t*>( p()->buffs.legacy_deathly_shadows ) );
    register_damage_buff( debug_cast<damage_buff_t*>( p()->buffs.legacy_finality_eviscerate ) );
    register_damage_buff( debug_cast<damage_buff_t*>( p()->buffs.legacy_finality_black_powder ) );

    register_damage_buff( p()->buffs.acrobatic_strikes );
    register_damage_buff( p()->buffs.between_the_eyes );
    register_damage_buff( p()->buffs.cold_blood );
    register_damage_buff( p()->buffs.fatebound_coin_heads );
    register_damage_buff( p()->buffs.finish_the_job );
    register_damage_buff( p()->buffs.flawless_form );
    register_damage_buff( p()->buffs.inspiring_strike );
    register_damage_buff( p()->buffs.kingsbane );
    register_damage_buff( p()->buffs.lingering_darkness );
    register_damage_buff( p()->buffs.lingering_darkness_dark_brew );
    register_damage_buff( p()->buffs.momentum_of_despair );
    register_damage_buff( p()->buffs.shadow_focus );
    register_damage_buff( p()->buffs.silent_storm );
    register_damage_buff( p()->buffs.symbolic_victory );
    register_damage_buff( p()->buffs.the_rotten );
    register_damage_buff( p()->buffs.unshakeable_drive );
    register_damage_buff( p()->buffs.zero_in );

    register_damage_buff( p()->buffs.double_trouble );
    register_damage_buff( p()->buffs.triple_threat );
    register_damage_buff( p()->buffs.jackpot );

    register_damage_buff( p()->buffs.mid1_outlaw_4pc );
    register_damage_buff( p()->buffs.mid2_assassination_2pc );
    register_damage_buff( p()->buffs.mid3_outlaw_4pc );

    if ( consumes_combo_points() )
    {
      affected_by.relentless_strikes = true;
      affected_by.ruthlessness = true;
    }

    // Auto-Consume Buffs on Execute
    auto register_consume_buff = [this]( buff_t* buff, bool condition, proc_t* proc = nullptr, timespan_t delay = timespan_t::zero(),
                                         bool on_background = false, bool decrement = false )
    {
      if ( condition )
      {
        consume_buffs.push_back( { buff, proc, delay, on_background, decrement } );
      }
    };

    register_consume_buff( p()->buffs.audacity, affected_by.audacity );
    register_consume_buff( p()->buffs.blindside, affected_by.blindside );
    // Special case for Coup de Grace as it is not consumed until the final impact
    // Killing Spree does not consume until the last_tick
    // Delayed for 1ms as it apppears to work with Black Powder Shadow Damage
    register_consume_buff( p()->buffs.cold_blood, ( p()->buffs.cold_blood->is_affecting( &ab::data() ) &&
                                                    ab::data().id() != p()->spec.secret_technique->id() &&
                                                    ab::data().id() != p()->talent.outlaw.killing_spree->id() &&
                                                    ab::data().id() != p()->spell.coup_de_grace->id() &&
                                                    ( secondary_trigger_type != secondary_trigger::COUP_DE_GRACE ||
                                                      ab::data().id() == p()->spell.coup_de_grace_damage_3->id() ) ),
                           cold_blood_consumed_proc, 1_ms );
    register_consume_buff( p()->buffs.unshakeable_drive, ( p()->buffs.unshakeable_drive->is_affecting( &ab::data() ) ||
                                                           affected_by.unshakeable_drive_2 || ab::data().id() == p()->spec.mutilate->id() ),
                           unshakeable_drive_consumed_proc, 201_ms, false, true ); // 2026-08-11 -- Delayed for Shadow Clone attacks
    register_consume_buff( p()->buffs.silent_storm, p()->buffs.silent_storm->is_affecting_crit_chance( &ab::data() ), nullptr, 1_ms ); // MIDNIGHT TOCHECK Shadow Clone timing
    register_consume_buff( p()->buffs.symbolic_victory, p()->buffs.symbolic_victory->is_affecting( &ab::data() ),
                           nullptr, p()->bugs ? 0_ms : 1_ms, false, true ); // 2024-08-12 -- Consumed immediatey, does not work with Shadowy Finishers
    register_consume_buff( p()->buffs.the_rotten, p()->buffs.the_rotten->is_affecting_direct( &ab::data() ), nullptr, 1_ms, false, true );
    register_consume_buff( p()->buffs.mid2_outlaw_4pc, affected_by.mid2_outlaw_4pc );
  }

  // Type Wrappers ============================================================

  static const rogue_action_state_t<base_t>* cast_state( const action_state_t* st )
  { return debug_cast<const rogue_action_state_t<base_t>*>( st ); }

  static rogue_action_state_t<base_t>* cast_state( action_state_t* st )
  { return debug_cast<rogue_action_state_t<base_t>*>( st ); }

  rogue_t* p()
  { return debug_cast<rogue_t*>( ab::player ); }

  const rogue_t* p() const
  { return debug_cast<const rogue_t*>( ab::player ); }

  rogue_td_t* td( player_t* t ) const
  { return p()->get_target_data( t ); }

  // Spell Data Helpers =======================================================

  void parse_spell_data( const spell_data_t* s )
  {
    if ( s->stance_mask() & 0x20000000)
      _requires_stealth = true;

    if ( s->flags( spell_attribute::SX_NO_STEALTH_BREAK ) )
      _breaks_stealth = false;

    for ( size_t i = 1; i <= s->effect_count(); i++ )
    {
      const spelleffect_data_t& effect = s->effectN( i );

      if ( effect.type() == E_APPLY_AURA && effect.subtype() == A_PERIODIC_DAMAGE )
      {
        ab::base_td_adder = effect.bonus( p() );
      }
      else if ( effect.type() == E_SCHOOL_DAMAGE )
      {
        ab::base_dd_adder = effect.bonus( p() );
      }
    }
  }

  void parse_damage_affecting_spell( const spell_data_t* spell, damage_affect_data& flags )
  {
    if ( !spell->ok() )
      return;

    for ( const spelleffect_data_t& effect : spell->effects() )
    {
      if ( !effect.ok() || !( effect.type() == E_APPLY_AURA ||
                              effect.subtype() == A_ADD_PCT_MODIFIER ||
                              effect.subtype() == A_ADD_PCT_LABEL_MODIFIER ) )
        continue;

      if ( ab::data().affected_by_all( effect ) )
      {
        switch ( effect.misc_value1() )
        {
          case P_GENERIC:
            flags.direct = true;
            flags.direct_percent = effect.percent();
            break;
          case P_TICK_DAMAGE:
            flags.periodic = true;
            flags.periodic_percent = effect.percent();
            break;
        }
      }
    }
  }

  // Action State =============================================================

  action_state_t* new_state() override
  {
    return new rogue_action_state_t<base_t>( this, ab::target );
  }

  void update_state( action_state_t* state, unsigned flags, result_amount_type rt ) override
  {
    // Exsanguinated bleeds snapshot hasted tick time when the ticks are rescheduled.
    // This will make snapshot_internal on haste updates discard the new value.
    if ( cast_state( state )->is_exsanguinated() )
    {
      flags &= ~STATE_HASTE;
    }
    
    ab::update_state( state, flags, rt );
  }

  void snapshot_state( action_state_t* state, result_amount_type rt ) override
  {
    int consume_cp = consumes_combo_points() ? as<int>( std::min( p()->current_cp(), p()->consume_cp_max() ) ) : 0;
    int effective_cp = consume_cp;

    if ( affected_by.mid2_outlaw_4pc && p()->buffs.mid2_outlaw_4pc->check() )
    {
      effective_cp = as<int>( p()->consume_cp_max() );
    }

    // Apply and Snapshot Supercharger Buffs
    // BracketSim legacy compatibility: a point charged by legacy Echoing
    // Reprimand has to be worth something to the finisher, or it is charged,
    // never spent, and sits at 100% uptime doing nothing - which is exactly
    // what the first attempt at this produced. The bonus is read off the
    // Supercharger SPELL so it is correct without the talent.
    const bool supercharged = p()->talent.rogue.supercharger->ok() ||
                              p()->legacy_covenant.echoing_reprimand->ok();
    if ( supercharged && consumes_supercharger() )
    {
      if ( range::any_of( p()->buffs.supercharger, []( const buff_t* buff ) { return buff->check(); } ) )
      {
        double bonus = p()->talent.rogue.supercharger->ok()
                           ? p()->talent.rogue.supercharger->effectN( 2 ).base_value()
                           : p()->find_spell( 470347 )->effectN( 2 ).base_value();
        effective_cp += as<int>( bonus + p()->talent.rogue.forced_induction->effectN( 1 ).base_value() );
      }
    }

    // BracketSim legacy (25 Nov 2026 audit #48): Shadowlands' Echoing Reprimand.
    if ( consumes_supercharger() && consume_cp > 0 && p()->legacy_echoing_reprimand_matches( consume_cp ) )
    {
      double er = p()->legacy_covenant.echoing_reprimand->effectN( 2 ).base_value();
      effective_cp = as<int>( er > 0 ? er : 7.0 );
    }

    auto rs = cast_state( state );
    rs->set_combo_points( consume_cp, effective_cp );
    rs->clear_exsanguinated();

    ab::snapshot_state( state, rt );
  }

  // Secondary Trigger Functions ==============================================

  bool is_secondary_action() const
  { return secondary_trigger_type != secondary_trigger::NONE && ab::background == true; }

  virtual void trigger_secondary_action( player_t* target, int cp = 0, timespan_t delay = timespan_t::zero() )
  {
    assert( is_secondary_action() );
    make_event<secondary_action_trigger_t<base_t>>( *ab::sim, target, this, cp, delay );
  }

  virtual void trigger_secondary_action( player_t* target, timespan_t delay )
  {
    trigger_secondary_action( target, 0, delay );
  }

  virtual void trigger_secondary_action( action_state_t* s, timespan_t delay = timespan_t::zero() )
  {
    assert( is_secondary_action() && s->action == this );
    make_event<secondary_action_trigger_t<base_t>>( *ab::sim, s, delay );
  }

  // Residual Trigger Functions ===============================================

  virtual void trigger_residual_action( const action_state_t* s, double multiplier = 1.0, bool unmitigated = true, bool reverse_target_da_multiplier = true, player_t* override_target = nullptr, bool trigger_event = true )
  {
    // Depending on the ability, may use unmitigated or mitigated results
    const double base_damage = unmitigated ? s->result_total : s->result_amount;
    // Target multipliers may not replicate to secondary targets, which requires reversing them out
    const double target_da_multiplier = ( unmitigated && reverse_target_da_multiplier ) ? ( 1.0 / s->target_da_multiplier ) : 1.0;
    // Target crit damage taken multipliers are baked into the result_crit_bonus and result_total
    // Since it's not currently in the action state, fetch this directly from the action to reverse out
    // Full value in result_total is multiplied by 1.0 + result_crit_bonus so need to factor that out
    const double target_crit_bonus_adjustment = ( unmitigated && reverse_target_da_multiplier && s->result_crit_bonus > 0 ) ?
      ( 1.0 + s->result_crit_bonus * ( 1.0 / s->action->composite_target_crit_damage_bonus_multiplier( s->target ) ) ) / ( 1.0 + s->result_crit_bonus ) : 1.0;

    // 2026-10-14 -- Scripted handling for residual Shadow school multipliers
    // Shadow damage residuals like Shadow Blades now apply the modifier to Physical abilities
    // This is not applied to Shadow abilities to avoid double-dipping, as they are already modified
    if ( affected_by.residual_shadow_multiplier && !dbc::has_common_school( s->action->get_school(), SCHOOL_SHADOW )  )
    {
      multiplier *= 1.0 + p()->talent.subtlety.deeper_daggers->effectN( 1 ).percent();
      multiplier *= 1.0 + p()->talent.subtlety.veiltouched->effectN( 1 ).percent();
      multiplier *= 1.0 + p()->talent.subtlety.dark_brew->effectN( 2 ).percent();
      multiplier *= 1.0 + p()->talent.subtlety.ancient_arts_2->effectN( 2 ).percent();
    }

    const double amount = base_damage * multiplier * target_da_multiplier * target_crit_bonus_adjustment;

    if ( amount <= 0 )
      return;

    player_t* primary_target = override_target ? override_target : s->target;

    p()->sim->print_log( "{} triggers residual {} for {:.2f} damage ({:.2f} * {:.3f} * {:.3f} * {:.3f}) on {}",
                         *p(), *this, amount, base_damage, multiplier, target_da_multiplier,
                         target_crit_bonus_adjustment, *primary_target );

    if ( !ab::callbacks || !trigger_event )
    {
      ab::execute_on_target( primary_target, amount );
    }
    else
    {
      // Trigger as an event so that this happens after the impact for proc/RPPM targeting purposes
      make_event( *p()->sim, 0_ms, [ this, amount, primary_target ]() {
        ab::execute_on_target( primary_target, amount );
      } );
    }
  }

  // Helper Functions =========================================================

  // Helper function for expressions. Returns the number of guaranteed generated combo points for
  // this ability, taking into account any potential buffs.
  virtual double generate_cp() const
  {
    double cp = 0;

    if ( ab::energize_type != action_energize::NONE && ab::energize_resource == RESOURCE_COMBO_POINT )
    {
      cp += ab::energize_amount;

      if ( affected_by.roll_the_bones_cp && p()->buffs.roll_the_bones->check_value() >= 2 )
      {
        cp += p()->spec.jackpot->effectN( 2 ).base_value();
      }

      if ( affected_by.shadow_blades_cp && p()->buffs.shadow_blades->check() )
      {
        // 2026-03-07 -- Shadow Blades CP multiplier is now done via modifiers rather than scripted
        cp += ab::energize_amount * p()->buffs.shadow_blades->data().effectN( 2 ).percent();
      }

      if ( affected_by.improved_ambush )
      {
        cp += p()->talent.rogue.improved_ambush->effectN( 1 ).base_value();
      }
    }

    return cp;
  }

  virtual bool procs_poison() const
  { return ab::weapon != nullptr && ab::has_amount_result(); }

  // 2022-10-23 -- As of the latest beta build it appears all expected abilities proc Deadly Poison
  virtual bool procs_deadly_poison() const
  { return procs_poison(); }

  // Generic rules for proccing Main Gauche, used by rogue_t::trigger_main_gauche()
  virtual bool procs_main_gauche() const
  { return false; }

  // Generic rules for proccing Fatal Flourish, used by rogue_t::trigger_fatal_flourish()
  virtual bool procs_fatal_flourish() const
  { return ab::callbacks && !ab::proc && ab::weapon != nullptr && ab::weapon->slot == SLOT_OFF_HAND; }

  // Generic rules for proccing Blade Flurry, used by rogue_t::trigger_blade_flurry()
  virtual bool procs_blade_flurry() const
  { return false; }

  // Generic rules for proccing Nimble Flurry, used by rogue_t::trigger_nimble_flurry()
  virtual bool procs_nimble_flurry() const
  { return false; }

  // Generic rules for proccing Shadow Blades, used by rogue_t::trigger_shadow_blades_attack()
  virtual bool procs_shadow_blades_damage() const
  { return true; }

  // Generic rules for proccing Danse Macabre, used by rogue_t::trigger_danse_macabre()
  virtual bool procs_danse_macabre() const
  { return ab::not_a_proc || !( ab::background || ab::trigger_gcd == 0_ms ); }

  // Generic rules for proccing Caustic Spatter, used by rogue_t::trigger_caustic_spatter()
  virtual bool procs_caustic_spatter() const
  { return dbc::has_common_school( ab::get_school(), SCHOOL_NATURE ); }

  // Generic rules for proccing Seal Fate, used by rogue_t::trigger_seal_fate()
  virtual bool procs_seal_fate() const
  { return ab::energize_type != action_energize::NONE && ab::energize_resource == RESOURCE_COMBO_POINT && ab::energize_amount > 0; }
  
  // Placeholder for actions which additionally proc Deal Fate when they proc Seal Fate
  virtual bool procs_deal_fate() const
  { return false; }

  // Generic rules for proccing Cold-Blooded Killer, used by rogue_t::trigger_cold_blood()
  virtual bool procs_cold_blood( const action_state_t* ) const
  { return ab::energize_type != action_energize::NONE && ab::energize_resource == RESOURCE_COMBO_POINT && ab::energize_amount > 0; }

  // Placeholder for actions which trigger Subtlety Shadow Clone attacks to be overridden
  virtual rogue_attack_t* shadow_clone_attack() const
  { return nullptr; }

  // Overridable wrapper for checking stealth requirement
  virtual bool requires_stealth() const
  {
    if ( affected_by.audacity && p()->buffs.audacity->check() )
      return false;

    if ( affected_by.blindside && p()->buffs.blindside->check() )
      return false;

    // BracketSim legacy (12 Nov 2026): Sepsis's buff (347037 effect 1, Modify Stance Mask) lets Ambush, Shadowstrike
    // and Cheap Shot be used out of stealth - as Shadowlands' requires_stealth(). It is NOT stealth for anything else.
    if ( _requires_stealth && p()->buffs.legacy_sepsis_stealth && p()->buffs.legacy_sepsis_stealth->check() &&
         ab::data().affected_by( p()->buffs.legacy_sepsis_stealth->data().effectN( 1 ) ) )
      return false;

    return _requires_stealth;
  }

  // Overridable wrapper for checking stealth breaking
  virtual bool breaks_stealth() const
  { return _breaks_stealth; }

  // Overridable function to determine whether an ability consumes CP resources
  virtual bool consumes_combo_points() const
  { return ab::base_costs[ RESOURCE_COMBO_POINT ] > 0; }

  // BracketSim legacy: Edge of Night. A damaging finisher rolls 3% per combo point spent (driver
  // effect 2); on a hit it deals the dagger's damage once per Blight stack on its target, 150 ms apart.
  // Upstream's rules: primary finishers only (not secondary casts), and only ones with an AP coefficient.
  void trigger_legacy_banshees_blight( const action_state_t* state )
  {
    auto& blight = p()->legacy_banshees_blight;
    if ( !blight.strike || is_secondary_action() || !consumes_combo_points() )
      return;
    if ( ab::attack_power_mod.direct <= 0.0 && ab::attack_power_mod.tick <= 0.0 )
      return;
    const auto rs = cast_state( state );
    const int stacks = td( rs->target )->debuffs.banshees_blight->check();
    if ( stacks <= 0 || !p()->rng().roll( rs->get_combo_points() * blight.driver->effectN( 2 ).percent() ) )
      return;
    player_t* target = rs->target;
    for ( int i = 0; i < stacks; ++i )
    {
      make_event( *ab::sim, i * 150_ms, [ this, target ] {
        p()->legacy_banshees_blight.strike->execute_on_target( target );
      } );
    }
  }

  // Overridable function to determine whether a finisher is working with Supercharger
  virtual bool consumes_supercharger() const
  { return consumes_combo_points() && ( ab::attack_power_mod.direct > 0.0 || ab::attack_power_mod.tick > 0.0 ); }

  double parry_chance( double exp, player_t* target ) const override
  {
    if ( td( target )->debuffs.fazed->up() )
      return 0.0;

    auto chance = ab::parry_chance(exp, target);
    return std::max( 0.0, chance );
  }

public:
  // Ability triggers
  void spend_combo_points( const action_state_t* );
  void trigger_auto_attack( const action_state_t* );
  void trigger_combo_point_gain( int, gain_t* gain = nullptr );
  void trigger_energy_refund();
  void trigger_poisons( const action_state_t* );

  void consume_supercharger( const action_state_t* state );
  void trigger_ancient_arts( const action_state_t* state );
  void trigger_blade_flurry( const action_state_t* );
  void trigger_blindside( const action_state_t* );
  void trigger_bloodfang( const action_state_t* );
  void trigger_caustic_spatter( const action_state_t* state );
  void trigger_caustic_spatter_debuff( const action_state_t* state );
  void trigger_cloud_cover( const action_state_t* state );
  void trigger_cold_blood( const action_state_t* state );
  void trigger_cut_to_the_chase( const action_state_t* state );
  void trigger_danse_macabre( const action_state_t* state );
  void trigger_deathstalkers_mark( const action_state_t* state, bool ignore_cp = false );
  bool trigger_deathstalkers_mark_debuff( const action_state_t* state, bool from_darkest_night = false );
  void trigger_doomblade( const action_state_t* );
  void trigger_echoing_reprimand( const action_state_t* state );
  void trigger_fatal_flourish( const action_state_t* );
  void trigger_fatebound_coinflip( const action_state_t* state, fatebound_t::coinflip_e result, timespan_t delay = timespan_t::zero() );
  void trigger_fatebound_edge_case( const action_state_t* state );
  void trigger_fazed( const action_state_t* state );
  void trigger_find_weakness( const action_state_t* state, timespan_t duration = timespan_t::min() );
  void trigger_goremaws_bite( const action_state_t* state );
  void trigger_hand_of_fate( const action_state_t*, bool biased = false, timespan_t current_delay = timespan_t::zero() );
  void trigger_keep_it_rolling();
  void trigger_lingering_shadow( const action_state_t* state );
  void trigger_main_gauche( const action_state_t* );
  void trigger_master_of_shadows();
  void trigger_nimble_flurry( const action_state_t* state );
  void trigger_opportunity( const action_state_t*, rogue_attack_t* action, double modifier = 1.0 );
  void trigger_legacy_guile_charm( const action_state_t* state );
  void trigger_palmed_bullets( const action_state_t* state );
  void trigger_poison_bomb( const action_state_t* );
  void trigger_relentless_strikes( const action_state_t* );
  void trigger_restless_blades( const action_state_t* );
  void trigger_ruthlessness_cp( const action_state_t* );
  void trigger_scent_of_blood();
  void trigger_scoundrel_strike( const action_state_t*, rogue_attack_t* action );
  void trigger_seal_fate( const action_state_t* );
  void trigger_secondary_poisoning( const action_state_t* state );
  void trigger_shadow_blades_attack( const action_state_t* );
  bool trigger_shadow_clone( const action_state_t* state, rogue_attack_t* action = nullptr, double chance = 0.0, timespan_t delay = 0_ms );
  void trigger_shadow_techniques( const action_state_t* );
  // BracketSim legacy compatibility: Count the Odds (conduit 244).
  void trigger_legacy_count_the_odds( const action_state_t* );
  void trigger_shadow_techniques_buff( const action_state_t*, bool ignore_shadowcraft = false );
  void trigger_shadow_techniques_cp( const action_state_t* );
  void trigger_supercharger();
  void trigger_unseen_blade( const action_state_t* state );
  void trigger_venomous_wounds( const action_state_t* );
  void trigger_weaponmaster( const action_state_t*, rogue_attack_t* );

  // General Methods ==========================================================

  void update_ready( timespan_t cd_duration = timespan_t::min() ) override
  {
    if ( secondary_trigger_type != secondary_trigger::NONE )
    {
      cd_duration = timespan_t::zero();
    }

    ab::update_ready( cd_duration );
  }

  timespan_t gcd() const override
  {
    timespan_t t = ab::gcd();

    // As per alpha notes: Now increases global cooldown recovery rate equal to your Haste while active, up to 25%.
    // Cap is not currently reflected anywhere in spell data, dummy script periodic in AR effect 7 
    if ( affected_by.adrenaline_rush_gcd && t != timespan_t::zero() && p()->buffs.adrenaline_rush->check() )
    {
      double reduction_multiplier = std::clamp( ( 1.0 / p()->cache.attack_haste() ) - 1.0, 0.0, 0.25 ) / 0.25;
      t -= ( 200_ms * reduction_multiplier );
    }

    return t;
  }

  double recharge_rate_multiplier( const cooldown_t& cd ) const override
  {
    double m = ab::recharge_rate_multiplier( cd );

    if ( affected_by.deadly_pursuit && p()->buffs.deadly_pursuit_cdr->check() && ab::cooldown == &cd )
    {
      m /= 1.0 + p()->spec.deadly_pursuit_cdr_buff->effectN( 1 ).percent();
    }

    return m;
  }

  virtual double combo_point_da_multiplier( const action_state_t* s ) const
  {
    if ( consumes_combo_points() )
    {
      return static_cast<double>( cast_state( s )->get_combo_points() );
    }

    return 1.0;
  }

  // BracketSim legacy (25 Nov 2026 audit #53, the author "fix everything"): Deeper Daggers' buff 341550 affects Shadow
  // Blades (121471 / 121474), Gloomblade (200758) and Flagellation (323654 / 345316) only - 9.2.7 sc_rogue.cpp:1305.
  // It was every Shadow-school hit, which Midnight made nearly all of Subtlety's damage.
  double legacy_deeper_daggers_multiplier() const
  {
    if ( !p()->buffs.legacy_deeper_daggers->check() )
      return 1.0;
    switch ( ab::data().id() )
    {
      case 121471: case 121474: case 200758: case 323654: case 345316:
        return 1.0 + p()->buffs.legacy_deeper_daggers->check_value();
      default:
        return ab::data().id() == p()->talent.subtlety.gloomblade->id() && ab::data().id() != 0
                   ? 1.0 + p()->buffs.legacy_deeper_daggers->check_value() : 1.0;
    }
  }

  double composite_da_multiplier( const action_state_t* state ) const override
  {
    double m = ab::composite_da_multiplier( state );

    m *= combo_point_da_multiplier( state );
    m *= legacy_deeper_daggers_multiplier();

    // Registered Damage Buffs
    for ( auto damage_buff : direct_damage_buffs )
      m *= damage_buff->is_stacking ? damage_buff->stack_value_direct() : damage_buff->value_direct();
    
    // Mastery
    if ( affected_by.mastery_executioner.direct || affected_by.mastery_potent_assassin.direct )
    {
      m *= 1.0 + p()->cache.mastery_value();
    }

    // Due to being scripted, Zoldyck and Lethal Dose are not affected by things that ignore target modifiers
    if ( affected_by.zoldyck_insignia &&
         state->target->health_percentage() < p()->spec.zoldyck_insignia->effectN( 2 ).base_value() )
    {
      m *= 1.0 + p()->spec.zoldyck_insignia->effectN( 1 ).percent();
    }

    if ( affected_by.legacy_zoldyck_insignia &&
         state->target->health_percentage() < p()->find_spell( 340083 )->effectN( 2 ).base_value() )
    {
      m *= 1.0 + p()->find_spell( 340083 )->effectN( 1 ).percent();
    }

    if ( affected_by.lethal_dose )
    {
      m *= 1.0 + ( p()->talent.assassination.lethal_dose->effectN( 1 ).percent() *
                   td( state->target )->lethal_dose_count() );
    }

    // Menacing Rush
    if ( affected_by.menacing_rush && p()->buffs.adrenaline_rush->check() )
    {
      m *= 1.0 + p()->talent.outlaw.adrenaline_rush->effectN( 4 ).percent();
    }

    if ( affected_by.menacing_rush_label && p()->buffs.adrenaline_rush->check() )
    {
      m *= 1.0 + p()->talent.outlaw.adrenaline_rush->effectN( 5 ).percent();
    }

    // Summarily Dispatched
    if ( affected_by.summarily_dispatched )
    {
      m *= 1.0 + ( p()->talent.outlaw.summarily_dispatched->effectN( 2 ).percent() *
        ( 1.0 + ( p()->buffs.between_the_eyes->check() > 0 ) * p()->spec.between_the_eyes->effectN( 4 ).percent() ) );
    }

    // Dark Shadow
    if ( affected_by.dark_shadow && p()->buffs.shadow_dance->check() )
    {
      m *= 1.0 + p()->spec.shadow_dance->effectN( 5 ).percent();
    }

    if ( affected_by.dark_shadow_additional && p()->buffs.shadow_dance->check() )
    {
      m *= 1.0 + p()->spec.shadow_dance->effectN( 4 ).percent();
    }

    // Death Perception
    if ( affected_by.death_perception_find_weakness && p()->buffs.find_weakness->check() )
    {
      m *= 1.0 + p()->spec.find_weakness_buff->effectN( 2 ).percent();
    }

    if ( affected_by.death_perception_shadow_blades && p()->buffs.shadow_blades->check() )
    {
      m *= 1.0 + p()->talent.subtlety.shadow_blades->effectN( 5 ).percent();
    }

    if ( affected_by.death_perception_shadow_dance && p()->buffs.shadow_dance->check() )
    {
      m *= 1.0 + p()->spec.shadow_dance->effectN( 2 ).percent();
    }

    // Perforated Veins
    if ( affected_by.perforated_veins && p()->buffs.find_weakness->check() )
    {
      m *= 1.0 + p()->spec.find_weakness_buff->effectN( 3 ).percent();
    }

    // Follow the Blood
    if ( affected_by.follow_the_blood.direct )
    {
      if ( p()->specialization() == ROGUE_ASSASSINATION )
      {
        if ( p()->get_active_dots( td( state->target )->dots.rupture ) >=
             as<unsigned int>( p()->talent.deathstalker.follow_the_blood->effectN( 2 ).base_value() ) )
        {
          m *= 1.0 + p()->talent.deathstalker.follow_the_blood->effectN( 1 ).percent();
        }
      }
      else if( p()->buffs.find_weakness->check() )
      {
        m *= 1.0 + p()->talent.deathstalker.follow_the_blood->effectN( 3 ).percent();
      }
    }

    // Unshakeable Drive Secondary Effect
    if ( affected_by.unshakeable_drive_2 && p()->buffs.unshakeable_drive->check() )
    {
      m *= 1.0 + p()->spell.unshakeable_drive_buff->effectN( 2 ).percent() *
        ( p()->buffs.unshakeable_drive->is_stacking ? p()->buffs.unshakeable_drive->stack() : p()->buffs.unshakeable_drive->up() );
    }

    // Darkest Night
    if ( affected_by.darkest_night )
    {
      if ( p()->buffs.darkest_night->up() && cast_state( state )->get_combo_points() >= COMBO_POINT_MAX )
      {
        m *= 1.0 + p()->spell.darkest_night_buff->effectN( 2 ).percent();
      }
    }

    // Delivered Doom
    if ( affected_by.delivered_doom && p()->talent.fatebound.delivered_doom->ok() )
    {
      if ( cast_state( state )->get_combo_points() >=
           as<int>( p()->talent.fatebound.delivered_doom->effectN( 2 ).base_value() ) )
      {
        m *= 1.0 + p()->talent.fatebound.delivered_doom->effectN( 1 ).percent();
      }
    }

    // MID1 Set Bonuses
    if ( affected_by.mid1_assassination_4pc && p()->set_bonuses.mid1_assassination_4pc->ok() &&
         td( state->target )->is_poisoned() )
    {
      m *= 1.0 + p()->set_bonuses.mid1_assassination_4pc->effectN( 2 ).percent();
    }

    if ( affected_by.mid1_subtlety_2pc )
    {
      // MIDNIGHT TOCHECK -- Supercharger?
      m *= 1.0 + ( p()->set_bonuses.mid1_subtlety_2pc->effectN( 1 ).percent() / 10.0 ) * cast_state( state )->get_combo_points();
    }

    return m;
  }

  double composite_ta_multiplier( const action_state_t* state ) const override
  {
    double m = ab::composite_ta_multiplier( state );
    m *= legacy_deeper_daggers_multiplier();

    // Registered Damage Buffs
    for ( auto damage_buff : periodic_damage_buffs )
      m *= damage_buff->is_stacking ? damage_buff->stack_value_periodic() : damage_buff->value_periodic();

    // Masteries for Assassination and Subtlety have periodic damage in a separate effect. Just to be sure, use that instead of direct mastery_value.
    if ( affected_by.mastery_executioner.periodic )
    {
      m *= 1.0 + p()->cache.mastery() * p()->mastery.executioner->effectN( 2 ).mastery_value();
    }

    if ( affected_by.mastery_potent_assassin.periodic )
    {
      m *= 1.0 + p()->cache.mastery() * p()->mastery.potent_assassin->effectN( 2 ).mastery_value();
    }

    // Due to being scripted, Zoldyck and Lethal Dose are not affected by things that ignore target modifiers
    if ( affected_by.zoldyck_insignia &&
         state->target->health_percentage() < p()->spec.zoldyck_insignia->effectN( 2 ).base_value() )
    {
      m *= 1.0 + p()->spec.zoldyck_insignia->effectN( 1 ).percent();
    }

    if ( affected_by.legacy_zoldyck_insignia &&
         state->target->health_percentage() < p()->find_spell( 340083 )->effectN( 2 ).base_value() )
    {
      m *= 1.0 + p()->find_spell( 340083 )->effectN( 1 ).percent();
    }

    if ( affected_by.lethal_dose )
    {
      m *= 1.0 + ( p()->talent.assassination.lethal_dose->effectN( 1 ).percent() *
                   td( state->target )->lethal_dose_count() );
    }

    // Follow the Blood
    if ( affected_by.follow_the_blood.periodic )
    {
      if ( p()->get_active_dots( td( state->target )->dots.rupture ) >=
           as<unsigned int>( p()->talent.deathstalker.follow_the_blood->effectN( 2 ).base_value() ) )
      {
        m *= 1.0 + p()->talent.deathstalker.follow_the_blood->effectN( 1 ).percent();
      }
    }

    return m;
  }

  double composite_target_multiplier( player_t* target ) const override
  {
    double m = ab::composite_target_multiplier( target );

    auto tdata = td( target );

    if ( affected_by.maim_mangle && tdata->dots.garrote->is_ticking() )
    {
      m *= 1.0 + p()->talent.assassination.systemic_failure->effectN( 1 ).percent();
    }

    if ( affected_by.deathmark )
    {
      m *= tdata->debuffs.deathmark->value_direct();
    }

    if ( affected_by.fazed_damage )
    {
      m *= tdata->debuffs.fazed->stack_value_direct();
    }

    if ( affected_by.mid2_assassination_4pc && tdata->dots.deadly_poison->is_ticking() )
    {
      m *= 1.0 + p()->set_bonuses.mid2_assassination_4pc->effectN( 1 ).percent();
    }

    return m;
  }

  double composite_target_crit_chance( player_t* target ) const override
  {
    double c = ab::composite_target_crit_chance( target );

    if ( affected_by.fazed_crit_chance && td( target )->debuffs.fazed->check() )
    {
      // 2026-05-04 -- No longer stacks with number of Fazed stacks as of hotfix
      c += td( target )->debuffs.fazed->value_crit_chance();
    }

    return c;
  }

  double composite_crit_chance() const override
  {
    double c = ab::composite_crit_chance();

    // Registered Damage Buffs
    for ( auto crit_chance_buff : crit_chance_buffs )
      c += crit_chance_buff->stack_value_crit_chance();

    if ( affected_by.dashing_scoundrel && p()->buffs.envenom->check() )
    {
      c += p()->spec.envenom->effectN( 5 ).percent() * p()->buffs.envenom->check();
    }

    if ( affected_by.master_assassins_mark )
    {
      c += p()->buffs.master_assassins_mark->value();
      c += p()->buffs.master_assassins_mark_aura->value();
    }

    if ( affected_by.darkest_night_crit && p()->buffs.darkest_night->up() )
    {
      if ( ab::pre_execute_state && cast_state( ab::pre_execute_state )->get_combo_points() >= COMBO_POINT_MAX )
      {
        c += 1.0 + p()->spell.darkest_night_buff->effectN( 4 ).percent();
      }
      // No CP state available this early as crit chance is calculated during state creation
      else if ( p()->current_effective_cp( true ) >= p()->consume_cp_max() )
      {
        c += 1.0 + p()->spell.darkest_night_buff->effectN( 4 ).percent();
      }
    }

    return c;
  }

  double composite_crit_damage_bonus_multiplier() const override
  {
    double cm = ab::composite_crit_damage_bonus_multiplier();

    if ( affected_by.momentum_of_despair && p()->buffs.momentum_of_despair->check() )
    {
      cm *= 1.0 + p()->spell.momentum_of_despair_buff->effectN( 2 ).percent();
    }

    if ( affected_by.planned_execution && p()->buffs.shadow_dance->check() )
    {
      cm *= 1.0 + p()->spec.shadow_dance->effectN( 9 ).percent();
    }

    return cm;
  }

  double composite_target_crit_damage_bonus_multiplier( player_t* target ) const override
  {
    double cm = ab::composite_target_crit_damage_bonus_multiplier( target );

    if ( affected_by.fazed_crit_damage )
    {
      // 2026-05-04 -- No longer stacks with number of Fazed stacks as of hotfix
      cm *= 1.0 + p()->talent.trickster.surprising_strikes->effectN( 1 ).percent() * td( target )->debuffs.fazed->up();
    }

    return cm;
  }

  timespan_t tick_time( const action_state_t* state ) const override
  {
    timespan_t tt = ab::tick_time( state );

    tt *= 1.0 / cast_state( state )->get_exsanguinated_rate();

    return tt;
  }

  virtual double composite_poison_flat_modifier( const action_state_t* ) const
  { return 0.0; }

  double cost_flat_modifier() const override
  { return ab::cost_flat_modifier(); }

  double cost_pct_multiplier() const override
  {
    double c = ab::cost_pct_multiplier();

    if ( affected_by.blindside )
    {
      c *= 1.0 + p()->buffs.blindside->check_value();
    }

    if ( affected_by.mid2_outlaw_4pc )
    {
      c *= 1.0 + p()->buffs.mid2_outlaw_4pc->check_value();
    }

    return c;
  }

  void consume_resource() override
  {
    // Abilities triggered as part of another ability (secondary triggers) do not consume resources
    if ( is_secondary_action() )
    {
      return;
    }

    ab::consume_resource();

    spend_combo_points( ab::execute_state );

    if ( ab::current_resource() == RESOURCE_ENERGY && ab::last_resource_cost > 0 )
    {
      if ( !ab::hit_any_target )
      {
        trigger_energy_refund();
      }
      else
      {
        // Energy Spend Mechanics

        // BracketSim legacy compatibility: Duskwalker's Patch. One second off
        // Deathmark for every 30 Energy spent, carrying the remainder forward.
        if ( p()->legendary.duskwalkers_patch )
        {
          const double per_tick = p()->find_spell( 340084 )->effectN( 2 ).base_value();
          const timespan_t reduction =
            timespan_t::from_seconds( p()->find_spell( 340084 )->effectN( 1 ).base_value() );
          p()->legendary.duskwalkers_patch_counter += ab::last_resource_cost;
          while ( per_tick > 0 && p()->legendary.duskwalkers_patch_counter >= per_tick )
          {
            p()->cooldowns.deathmark->adjust( -reduction );
            p()->legendary.duskwalkers_patch_counter -= per_tick;
            p()->procs.duskwalkers_patch->occur();
          }
        }
      }

      // 2024-09-07 -- Thistle Tea now triggers automatically when Energy drops low enough
      if ( p()->talent.rogue.thistle_tea_auto->ok() && p()->cooldowns.thistle_tea->current_charge > 0 )
      {
        if ( p()->resources.current[ RESOURCE_ENERGY ] < p()->talent.rogue.thistle_tea_auto->effectN( 2 ).resource( RESOURCE_ENERGY ) )
        {
          p()->active.thistle_tea_auto->execute();
        }
      }
    }
  }

  void execute() override
  {
    // BracketSim legacy (12 Nov 2026): a use spends Sepsis's buff unless real stealth already allowed it (9.2.7).
    if ( _requires_stealth && p()->buffs.legacy_sepsis_stealth && p()->buffs.legacy_sepsis_stealth->check() &&
         ab::data().affected_by( p()->buffs.legacy_sepsis_stealth->data().effectN( 1 ) ) &&
         !p()->stealthed( STEALTH_STANCE ) )
      p()->buffs.legacy_sepsis_stealth->decrement();

    ab::execute();

    if ( ab::hit_any_target )
    {
      trigger_auto_attack( ab::execute_state );
      trigger_ruthlessness_cp( ab::execute_state );

      if ( ab::energize_type != action_energize::NONE && ab::energize_resource == RESOURCE_COMBO_POINT )
      {
        if ( affected_by.shadow_blades_cp && ab::energize_amount > 0 && p()->buffs.shadow_blades->up() )
        {
          // 2026-03-07 -- Shadow Blades CP multiplier is now done via modifiers rather than scripted
          const int shadow_blades_cp = as<int>( ab::energize_amount * p()->buffs.shadow_blades->data().effectN( 2 ).percent() );
          trigger_combo_point_gain( shadow_blades_cp, p()->gains.shadow_blades );
        }

        if ( affected_by.roll_the_bones_cp && p()->buffs.roll_the_bones->check_value() >= 2 )
        {
          trigger_combo_point_gain( as<int>( p()->spec.jackpot->effectN( 2 ).base_value() ), p()->gains.roll_the_bones );
        }

        if ( affected_by.improved_ambush )
        {
          trigger_combo_point_gain( as<int>( p()->talent.rogue.improved_ambush->effectN( 1 ).base_value() ), p()->gains.improved_ambush );
        }

        if ( p()->buffs.premeditation->up() )
        {
          trigger_combo_point_gain( as<int>( p()->talent.subtlety.premeditation->effectN( 1 ).base_value() ), p()->gains.premeditation );
          p()->buffs.premeditation->expire();
        }

        // Shadow Techniques gains are the last thing to be evaluated in order to reduce buff stack consume waste
        trigger_shadow_techniques_cp( ab::execute_state );
      }

      trigger_relentless_strikes( ab::execute_state );
      trigger_ancient_arts( ab::execute_state );
      trigger_legacy_banshees_blight( ab::execute_state );
      trigger_danse_macabre( ab::execute_state );
    }

    // Trigger the 1ms delayed breaking of all stealth buffs
    if ( p()->stealthed( STEALTH_BASIC | STEALTH_SHADOWMELD ) && breaks_stealth() )
    {
      p()->break_stealth();
    }

    // Expire On-Cast Fading Buffs
    for ( consume_buff_t& consume_buff : consume_buffs )
    {
      if ( consume_buff.on_background || !ab::background || ( is_secondary_action() && ab::not_a_proc ) )
      {
        if ( consume_buff.buff->check() )
        {
          if ( consume_buff.decrement )
          {
            if ( consume_buff.delay > 0_s )
              make_event( *p()->sim, consume_buff.delay, [ consume_buff ] { consume_buff.buff->decrement(); } );
            else
              consume_buff.buff->decrement();
          }
          else
          {
            consume_buff.buff->expire( consume_buff.delay );
          }
          if ( consume_buff.proc )
            consume_buff.proc->occur();
        }
      }
    }

    // Debugging
    if ( p()->sim->log && ab::execute_state )
    {
      const auto rs = cast_state( ab::execute_state );
      if ( rs->get_exsanguinated_rate() != 1.0 )
      {
        p()->sim->print_log( "{} casts {} with initial exsanguinated rate of {:.1f}", *p(), *this, rs->get_exsanguinated_rate() );
      }
    }
  }

  void schedule_travel( action_state_t* state ) override
  {
    ab::schedule_travel( state );

    trigger_seal_fate( state );
    trigger_poisons( state );
  }

  bool ready() override
  {
    if ( !ab::ready() )
      return false;

    if ( consumes_combo_points() && p()->current_cp() < ab::base_costs[ RESOURCE_COMBO_POINT ] )
      return false;

    // For abilities that require stance changes, aura lag can impact client ready checks
    if ( requires_stealth() && !p()->stealthed( STEALTH_STANCE, true ) )
    {
      return false;
    }

    return true;
  }

  std::unique_ptr<expr_t> create_expression( util::string_view name_str ) override;
};

// ==========================================================================
// Rogue Attack Classes
// ==========================================================================

struct rogue_heal_t : public rogue_action_t<heal_t>
{
  rogue_heal_t( util::string_view n, rogue_t* p,
                       const spell_data_t* s = spell_data_t::nil(),
                       util::string_view o = {} )
    : base_t( n, p, s, o )
  {
    harmful = false;
    set_target( p );
  }

  bool breaks_stealth() const override
  { return false; }
};

struct rogue_spell_t : public rogue_action_t<spell_t>
{
  rogue_spell_t( util::string_view n, rogue_t* p,
                        const spell_data_t* s = spell_data_t::nil(),
                        util::string_view o = {} )
    : base_t( n, p, s, o )
  {}
};

// BracketSim legacy (25 Nov 2026 audit #45): Dashing Scoundrel works on Envenom effect 3's spell list in the 9.2.7
// data - Deadly (2818 / 2823 / 113780), Wound (8679 / 8680), Envenom (32645), Poison Bomb (255546), Slaughter (323660);
// not Instant Poison.
static bool legacy_dashing_scoundrel_spell( unsigned id )
{
  switch ( id )
  {
    case 2818: case 2823: case 113780: case 8679: case 8680: case 32645: case 255546: case 323660:
      return true;
    default:
      return false;
  }
}

struct rogue_attack_t : public rogue_action_t<melee_attack_t>
{
  rogue_attack_t( util::string_view n, rogue_t* p,
                         const spell_data_t* s = spell_data_t::nil(),
                         util::string_view o = {} )
    : base_t( n, p, s, o )
  {
    special = true;
  }

  void impact( action_state_t* state ) override
  {
    base_t::impact( state );

    trigger_main_gauche( state );
    trigger_fatal_flourish( state );
    trigger_blade_flurry( state );
    trigger_nimble_flurry( state );
    trigger_lingering_shadow( state );
    trigger_shadow_blades_attack( state );
    trigger_bloodfang( state );
    trigger_caustic_spatter( state );
    trigger_cloud_cover( state );
    trigger_deathstalkers_mark( state );
    trigger_cold_blood( state );
    trigger_goremaws_bite( state );
    trigger_legacy_dashing_scoundrel( state );
  }

  void tick( dot_t* d ) override
  {
    base_t::tick( d );

    trigger_shadow_blades_attack( d->state );
    trigger_caustic_spatter( d->state );
    trigger_cloud_cover( d->state );
    trigger_legacy_dashing_scoundrel( d->state );
  }

  // BracketSim legacy (25 Nov 2026 audit #45): Dashing Scoundrel - while Envenom is up, critical impacts AND ticks of
  // the listed spells give 1 Energy (340426; 9.2.7 sc_rogue.cpp:1984-1993), and those spells get +15% crit chance
  // (340081 effect 1). It was poison impacts only, Instant Poison included.
  void trigger_legacy_dashing_scoundrel( const action_state_t* state )
  {
    if ( p()->legendary.dashing_scoundrel && state->result == RESULT_CRIT && p()->buffs.envenom->check() &&
         legacy_dashing_scoundrel_spell( data().id() ) )
      p()->resource_gain( RESOURCE_ENERGY, p()->find_spell( 340426 )->effectN( 1 ).resource( RESOURCE_ENERGY ),
                          p()->gains.dashing_scoundrel, this );
  }

  double composite_crit_chance() const override
  {
    double c = base_t::composite_crit_chance();
    if ( p()->legendary.dashing_scoundrel && p()->buffs.envenom->check() && legacy_dashing_scoundrel_spell( data().id() ) )
      c += p()->find_spell( 340081 )->effectN( 1 ).percent();
    return c;
  }
};

// BracketSim legacy compatibility: Essence of Bloodfang.
// Spell 340424 is a Periodic Health Leech. action_t::parse_effect_data only
// parses the damage half of that aura, so the leech heal is driven explicitly
// from each tick using the effect's own value multiplier.
struct bloodfang_t : public rogue_attack_t
{
  struct bloodfang_heal_t : public rogue_heal_t
  {
    bloodfang_heal_t( util::string_view name, rogue_t* p ) :
      rogue_heal_t( name, p, p->find_spell( 340424 ) )
    {
      background = direct_tick = not_a_proc = true;
      may_crit = false;
      dot_duration = timespan_t::zero();
      base_dd_min = base_dd_max = 0.0;
      attack_power_mod.direct = attack_power_mod.tick = 0.0;
      spell_power_mod.direct = spell_power_mod.tick = 0.0;
    }

    // The healed amount is a share of damage that already went through every
    // multiplier, so none of them may be applied a second time here.
    double composite_versatility( const action_state_t* ) const override
    { return 1.0; }

    double composite_player_multiplier( const action_state_t* ) const override
    { return 1.0; }

    double composite_da_multiplier( const action_state_t* ) const override
    { return 1.0; }

    result_amount_type amount_type( const action_state_t*, bool ) const override
    { return result_amount_type::HEAL_OVER_TIME; }
  };

  bloodfang_heal_t* heal;
  const double leech_multiplier;

  bloodfang_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->find_spell( 340424 ) ),
    heal( p->get_background_action<bloodfang_heal_t>( "bloodfang_heal" ) ),
    leech_multiplier( p->find_spell( 340424 )->effectN( 1 ).m_value() )
  {
    internal_cooldown->duration = p->find_spell( 340079 )->internal_cooldown();
    add_child( heal );
  }

  void tick( dot_t* d ) override
  {
    rogue_attack_t::tick( d );

    if ( heal && d->state->result_amount > 0 )
    {
      heal->base_dd_min = heal->base_dd_max = d->state->result_amount * leech_multiplier;
      heal->execute();
    }
  }
};

// ==========================================================================
// Poisons
// ==========================================================================

struct rogue_poison_t : public rogue_attack_t
{
  bool is_lethal;
  parsed_value_t<double> base_proc_chance;

  rogue_poison_t( util::string_view name, rogue_t* p, const spell_data_t* s,
                  bool is_lethal = false, bool triggers_procs = false ) :
    actions::rogue_attack_t( name, p, s ),
    is_lethal( is_lethal ),
    base_proc_chance()
  {
    background = dual = true;
    proc = !triggers_procs;
    callbacks = triggers_procs;

    trigger_gcd = timespan_t::zero();

    base_proc_chance = p->get_passive_value( data(), "proc_chance", 0.01 );

    // BracketSim legacy compatibility: the conduit Lethal Poisons (240) raises
    // the INSTANT damage of the lethal poisons - Deadly, Instant, Wound and
    // Amplifying - and leaves Deadly Poison's dot alone. This build already
    // knows which poisons are lethal, so the flag is the gate; base_dd_multiplier
    // is the direct-damage half only, which is exactly the half the conduit
    // names. Shadowlands did it with apply_affecting_conduit and a spell family
    // mask; spell 341539 is not in Midnight, so the rank value is applied here.
    // 25 Nov 2026 audit #52: 341539's affected spells (9.2.7 data) - Deadly (2818 / 2823 / 113780), Wound (8679 /
    // 8680) and Slaughter (323660); Instant Poison is not on it.
    switch ( data().id() )
    {
      case 2818: case 2823: case 113780: case 8679: case 8680: case 323660:
        base_dd_multiplier *= 1.0 + p->legacy_conduits.percent( 240 );
        break;
      default:
        break;
    }
  }

  timespan_t execute_time() const override
  {
    return timespan_t::zero();
  }

  virtual double proc_chance( const action_state_t* source_state ) const
  {
    if ( base_proc_chance == 0.0 )
      return 0.0;

    auto chance = base_proc_chance;
    chance += p()->buffs.envenom->stack_value();

    // Dragon-Tempered Blades' percent modifier applies after and to runtime buffs like Envenom
    if ( affected_by.dragon_tempered_blades )
    {
      chance *= 1.0 + p()->talent.assassination.dragon_tempered_blades->effectN( 2 ).percent();
    }

    // Applied after Dragon-Tempered Blades' modifer for Thrown Precision and Poisoned Knife
    return chance.value() + rogue_t::cast_attack( source_state->action )->composite_poison_flat_modifier( source_state );
  }

  virtual void trigger( const action_state_t* source_state )
  {
    // 2025-05-01 -- Terrible hack due to the discovery that Thrown Precision can roll poisons twice
    if ( p()->bugs && p()->talent.assassination.thrown_precision->ok() && source_state->result == RESULT_CRIT &&
         rogue_t::cast_attack( source_state->action )->data().id() == p()->spec.fan_of_knives->id() )
    {
      sim->print_debug( "{} procs poison from thrown_precision {}, target={} source={}", *player, *this,
                        *source_state->target, *source_state->action );

      execute_on_target( source_state->target );
    }

    const double chance = proc_chance( source_state );
    bool result = rng().roll( chance );

    sim->print_debug( "{} attempts to proc poison {}, target={} source={} proc_chance={}: {}", *player, *this,
                      *source_state->target, *source_state->action, chance, result );

    if ( !result )
      return;

    execute_on_target( source_state->target );

    // 2026-01-04 -- Deathmark now causes lethal poisons to trigger twice
    // 2026-03-02 -- Abilities scripted to have 100% poison application rate appear to not trigger this
    if ( is_lethal && p()->talent.assassination.deathmark->ok() && td( source_state->target )->dots.deathmark->is_ticking()
         && ( !p()->bugs || chance < 1.0 ) )
    {
      execute_on_target( source_state->target );
    }

    // 2026-09-13 -- Wound Poison double hit is not in spell data
    if ( affected_by.mid2_assassination_4pc )
    {
      execute_on_target( source_state->target );
    }

    // MIDNIGHT TOCHECK -- Does this trigger twice with Deathmark?
    trigger_secondary_poisoning( source_state );

    // Legacy Azerite: Double Dose counts the poison procs from one Mutilate; a
    // proc off both weapons in the same cast fires the extra hit.
    if ( p()->azerite.double_dose.ok() &&
         ( source_state->action->name_str == "mutilate_mh" || source_state->action->name_str == "mutilate_oh" ) )
    {
      p()->buffs.legacy_double_dose->trigger();
    }
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );

    if ( is_lethal && state->result_amount > 0 )
    {
      if ( td( state->target )->dots.kingsbane->is_ticking() )
        p()->buffs.kingsbane->trigger();
    }

    // BracketSim legacy: Dashing Scoundrel's Energy and crit now live in rogue_attack_t (25 Nov 2026 audit #45).
  }
};

// Deadly Poison ============================================================

struct deadly_poison_t : public rogue_poison_t
{
  struct deadly_poison_dd_t : public rogue_poison_t
  {
    deadly_poison_dd_t( util::string_view name, rogue_t* p, const spell_data_t* s ) :
      rogue_poison_t( name, p, s, true, true )
    {
    }

    // BracketSim (12 Oct 2026): weapon procs that roll on poison hits listen here (player_t::bracketsim).
    void impact( action_state_t* s ) override
    {
      rogue_poison_t::impact( s );
      if ( result_is_hit( s->result ) )
        for ( auto& listener : p()->bracketsim.poison_hit_listeners )
          listener( s->target, p()->bracketsim.poison_source_weapon );
    }
  };

  struct deadly_poison_dot_t : public rogue_poison_t
  {
    deadly_poison_dot_t( util::string_view name, rogue_t* p, const spell_data_t* s ) :
      rogue_poison_t( name, p, s, true, true )
    {
    }
  };

  deadly_poison_dd_t* proc_instant;
  deadly_poison_dot_t* proc_dot;

  deadly_poison_t( util::string_view name, rogue_t* p ) :
    rogue_poison_t( name, p, p->talent.assassination.deadly_poison, true ),
    proc_instant( nullptr ), proc_dot( nullptr )
  {
    proc_instant = p->get_background_action<deadly_poison_dd_t>(
      "deadly_poison_instant", p->spec.deadly_poison_instant );
    proc_dot = p->get_background_action<deadly_poison_dot_t>(
      "deadly_poison_dot", p->talent.assassination.deadly_poison->effectN( 1 ).trigger() );

    add_child( proc_instant );
    add_child( proc_dot );
  }

  void impact( action_state_t* state ) override
  {
    rogue_poison_t::impact( state );

    rogue_td_t* tdata = td( state->target );
    if ( tdata->dots.deadly_poison->is_ticking() )
    {
      proc_instant->set_target( state->target );
      proc_instant->execute();
    }
    proc_dot->set_target( state->target );
    proc_dot->execute();
  }
};

// Instant Poison ===========================================================

struct instant_poison_t : public rogue_poison_t
{
  struct instant_poison_dd_t : public rogue_poison_t
  {
    instant_poison_dd_t( util::string_view name, rogue_t* p, const spell_data_t* s ) :
      rogue_poison_t( name, p, s, true, true )
    {
    }

    // BracketSim (12 Oct 2026): weapon procs that roll on poison hits listen here (player_t::bracketsim).
    void impact( action_state_t* s ) override
    {
      rogue_poison_t::impact( s );
      if ( result_is_hit( s->result ) )
        for ( auto& listener : p()->bracketsim.poison_hit_listeners )
          listener( s->target, p()->bracketsim.poison_source_weapon );
    }
  };

  instant_poison_t( util::string_view name, rogue_t* p ) :
    rogue_poison_t( name, p, p->spell.instant_poison, true )
  {
    impact_action = p->get_background_action<instant_poison_dd_t>(
      "instant_poison", p->spell.instant_poison->effectN( 1 ).trigger() );
  }
};

// Wound Poison =============================================================

struct wound_poison_t : public rogue_poison_t
{
  struct wound_poison_dd_t : public rogue_poison_t
  {
    wound_poison_dd_t( util::string_view name, rogue_t* p, const spell_data_t* s ) :
      rogue_poison_t( name, p, s, true, true )
    {
    }

    void impact( action_state_t* state ) override
    {
      rogue_poison_t::impact( state );
      td( state->target )->debuffs.wound_poison->trigger();
      if ( !sim->overrides.mortal_wounds && state->target->debuffs.mortal_wounds )
      {
        state->target->debuffs.mortal_wounds->trigger( data().duration() );
      }
    }
  };

  wound_poison_t( util::string_view name, rogue_t* p ) :
    rogue_poison_t( name, p, p->spell.wound_poison, true )
  {
    affected_by.mid2_assassination_4pc = p->set_bonuses.mid2_assassination_4pc->ok();
    impact_action = p->get_background_action<wound_poison_dd_t>(
      "wound_poison", p->spell.wound_poison->effectN( 1 ).trigger() );
  }
};

// Amplifying Poison ========================================================

struct amplifying_poison_t : public rogue_poison_t
{
  struct amplifying_poison_dd_t : public rogue_poison_t
  {
    amplifying_poison_dd_t( util::string_view name, rogue_t* p, const spell_data_t* s ) :
      rogue_poison_t( name, p, s, true, true )
    {
    }

    void impact( action_state_t* state ) override
    {
      rogue_poison_t::impact( state );
      td( state->target )->debuffs.amplifying_poison->trigger();
    }
  };

  amplifying_poison_t( util::string_view name, rogue_t* p ) :
    rogue_poison_t( name, p, p->talent.assassination.amplifying_poison, true )
  {
    impact_action = p->get_background_action<amplifying_poison_dd_t>(
      "amplifying_poison", p->talent.assassination.amplifying_poison->effectN( 3 ).trigger() );
  }
};

// Atrophic Poison ==========================================================

struct atrophic_poison_t : public rogue_poison_t
{
  struct atrophic_poison_proc_t : public rogue_poison_t
  {
    atrophic_poison_proc_t( util::string_view name, rogue_t* p ) :
      rogue_poison_t( name, p, p->talent.rogue.atrophic_poison->effectN( 1 ).trigger(), false, true )
    {
    }

    void impact( action_state_t* state ) override
    {
      rogue_poison_t::impact( state );
      td( state->target )->debuffs.atrophic_poison->trigger();
    }
  };

  atrophic_poison_t( util::string_view name, rogue_t* p ) :
    rogue_poison_t( name, p, p->talent.rogue.atrophic_poison )
  {
    impact_action = p->get_background_action<atrophic_poison_proc_t>( "atrophic_poison" );
  }
};

// Crippling Poison =========================================================

struct crippling_poison_t : public rogue_poison_t
{
  struct crippling_poison_proc_t : public rogue_poison_t
  {
    crippling_poison_proc_t( util::string_view name, rogue_t* p ) :
      rogue_poison_t( name, p, p->spell.crippling_poison->effectN( 1 ).trigger(), false, true )
    { }

    void impact( action_state_t* state ) override
    {
      rogue_poison_t::impact( state );
      if ( !state->target->is_boss() )
      {
        td( state->target )->debuffs.crippling_poison->trigger();
      }
    }
  };

  crippling_poison_t( util::string_view name, rogue_t* p ) :
    rogue_poison_t( name, p, p->spell.crippling_poison )
  {
    impact_action = p->get_background_action<crippling_poison_proc_t>( "crippling_poison" );
  }
};

// Numbing Poison ===========================================================

struct numbing_poison_t : public rogue_poison_t
{
  struct numbing_poison_proc_t : public rogue_poison_t
  {
    numbing_poison_proc_t( util::string_view name, rogue_t* p ) :
      rogue_poison_t( name, p, p->talent.rogue.numbing_poison->effectN( 1 ).trigger() )
    { }

    void impact( action_state_t* state ) override
    {
      rogue_poison_t::impact( state );
      td( state->target )->debuffs.numbing_poison->trigger();
    }
  };

  numbing_poison_t( util::string_view name, rogue_t* p ) :
    rogue_poison_t( name, p, p->talent.rogue.numbing_poison )
  {
    impact_action = p->get_background_action<numbing_poison_proc_t>( "numbing_poison" );
  }
};

// Apply Poison =============================================================

struct apply_poison_t : public action_t
{
  bool executed;

  apply_poison_t( rogue_t* p, util::string_view options_str ) :
    action_t( ACTION_OTHER, "apply_poison", p ),
    executed( false )
  {
    std::string lethal_str;
    std::string lethal_dtb_str;
    std::string nonlethal_str;
    std::string nonlethal_dtb_str;

    add_option( opt_string( "lethal", lethal_str ) );
    add_option( opt_string( "lethal_dtb", lethal_dtb_str ) );
    add_option( opt_string( "nonlethal", nonlethal_str ) );
    add_option( opt_string( "nonlethal_dtb", nonlethal_dtb_str ) );
    parse_options( options_str );

    trigger_gcd = timespan_t::zero();
    harmful = false;
    set_target( p );

    if ( p->main_hand_weapon.type != WEAPON_NONE || p->off_hand_weapon.type != WEAPON_NONE )
    {
      if ( !p->active.lethal_poison )
      {
        if ( lethal_str.empty() )
        {
          lethal_str = get_default_lethal_poison( p );
        }
        
        p->active.lethal_poison = get_poison( p, lethal_str );
        if ( p->active.lethal_poison )
        {
          sim->print_log( "{} applies lethal poison {}", *p, *p->active.lethal_poison );
        }
      }

      if ( !p->active.nonlethal_poison )
      {
        if ( nonlethal_str.empty() )
        {
          nonlethal_str = get_default_nonlethal_poison_dtb( p );;
        }

        p->active.nonlethal_poison = get_poison( p, nonlethal_str );
        if ( p->active.nonlethal_poison )
        {
          sim->print_log( "{} applies non-lethal poison {}", *p, *p->active.nonlethal_poison );
        }
      }

      if ( p->talent.assassination.dragon_tempered_blades->ok() )
      {
        if ( !p->active.lethal_poison_dtb )
        {
          if ( lethal_dtb_str.empty() || get_poison( p, lethal_dtb_str ) == p->active.lethal_poison )
          {
            lethal_dtb_str = get_default_lethal_poison_dtb( p );
          }

          p->active.lethal_poison_dtb = get_poison( p, lethal_dtb_str );
          if ( p->active.lethal_poison_dtb )
          {
            sim->print_log( "{} applies second lethal poison {}", *p, *p->active.lethal_poison_dtb );
          }

          if ( nonlethal_dtb_str.empty() || get_poison( p, nonlethal_dtb_str ) == p->active.nonlethal_poison )
          {
            nonlethal_dtb_str = get_default_nonlethal_poison_dtb( p );
          }

          p->active.nonlethal_poison_dtb = get_poison( p, nonlethal_dtb_str );
          if ( p->active.nonlethal_poison_dtb )
          {
            sim->print_log( "{} applies second non-lethal poison {}", *p, *p->active.nonlethal_poison_dtb );
          }
        }
      }
    }
  }

  std::string get_default_lethal_poison( rogue_t* p )
  {
    if ( p->talent.assassination.amplifying_poison->ok() && !p->talent.assassination.dragon_tempered_blades->ok() )
      return "amplifying";

    if ( p->talent.assassination.deadly_poison->ok() )
      return "deadly";

    return "instant";
  }

  std::string get_default_lethal_poison_dtb( rogue_t* p )
  {
    if ( p->active.lethal_poison && p->active.lethal_poison->data().id() == p->talent.assassination.deadly_poison->id() )
    {
      return p->talent.assassination.amplifying_poison->ok() ? "amplifying" : "instant";
    }
    else
    {
      return "deadly";
    }
  }

  std::string get_default_nonlethal_poison( rogue_t* )
  {
    return "crippling";
  }

  std::string get_default_nonlethal_poison_dtb( rogue_t* p )
  {
    if ( p->active.nonlethal_poison && p->active.nonlethal_poison->data().id() == p->spell.crippling_poison->id() )
    {
      if ( p->talent.rogue.numbing_poison->ok() )
        return "numbing";
      else if ( p->talent.rogue.atrophic_poison->ok() )
        return "atrophic";
      
      return "none";
    }
    else
    {
      return "crippling";
    }
  }

  rogue_poison_t* get_poison( rogue_t* p, util::string_view poison_name )
  {
    if ( poison_name == "none" || poison_name.empty() )
      return nullptr;
    else if ( poison_name == "deadly" )
      return p->get_background_action<deadly_poison_t>( "deadly_poison_driver" );
    else if ( poison_name == "instant" )
      return p->get_background_action<instant_poison_t>( "instant_poison_driver" );
    else if ( poison_name == "amplifying" )
      return p->get_background_action<amplifying_poison_t>( "amplifying_poison_driver" );
    else if ( poison_name == "wound" )
      return p->get_background_action<wound_poison_t>( "wound_poison_driver" );
    else if ( poison_name == "atrophic" )
      return p->get_background_action<atrophic_poison_t>( "atrophic_poison_driver" );
    else if ( poison_name == "crippling" )
      return p->get_background_action<crippling_poison_t>( "crippling_poison_driver" );
    else if ( poison_name == "numbing" )
      return p->get_background_action<numbing_poison_t>( "numbing_poison_driver" );

    sim->error( "Player {} attempting to apply unknown poison {}.", *p, poison_name );
    return nullptr;
  }

  void reset() override
  {
    action_t::reset();
    executed = false;
  }

  void execute() override
  {
    executed = true;
    sim->print_log( "{} performs {}", *player, *this );
  }

  bool ready() override
  {
    return !executed;
  }
};

// ==========================================================================
// Attacks
// ==========================================================================

// Melee Attack =============================================================

struct melee_t : public rogue_attack_t
{
  int sync_weapons;
  bool first;
  bool canceled;
  timespan_t prev_scheduled_time;

  melee_t( const char* name, const char* reporting_name, rogue_t* p, int sw ) :
    rogue_attack_t( name, p ), sync_weapons( sw ), first( true ), canceled( false ),
    prev_scheduled_time( timespan_t::zero() )
  {
    background = repeating = may_glance = may_crit = true;
    allow_class_ability_procs = not_a_proc = true;
    special = false;
    school = SCHOOL_PHYSICAL;
    trigger_gcd = timespan_t::zero();
    weapon_multiplier = 1.0;
    name_str_reporting = reporting_name;

    if ( p->dual_wield() )
      base_hit -= 0.19;
  }

  void reset() override
  {
    rogue_attack_t::reset();
    first = true;
    canceled = false;
    prev_scheduled_time = timespan_t::zero();
  }

  timespan_t execute_time() const override
  {
    timespan_t t = rogue_attack_t::execute_time();
    
    if ( first )
    {
      return ( weapon->slot == SLOT_OFF_HAND ) ? ( sync_weapons ? timespan_t::zero() : t / 2 ) : timespan_t::zero();
    }

    // If we cancel the swing timer mid-fight, use the previous swing timer
    if ( canceled )
    {
      return std::min( t, std::max( prev_scheduled_time - p()->sim->current_time(), timespan_t::zero() ) );
    }

    return t;
  }

  void schedule_execute( action_state_t* state ) override
  {
    rogue_attack_t::schedule_execute( state );

    if ( first )
    {
      first = false;
      p()->sim->print_log( "{} schedules AA start {} with {} swing timer", *p(), *this, time_to_execute );
    }

    if ( canceled )
    {
      canceled = false;
      prev_scheduled_time = timespan_t::zero();
      p()->sim->print_log( "{} schedules AA restart {} with {} swing timer remaining", *p(), *this, time_to_execute );
    }
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );

    trigger_shadow_techniques( state );

    if ( result_is_hit( state->result ) )
    {
      p()->buffs.acrobatic_strikes->trigger();

      if ( p()->active.deathstalker.hunt_them_down && p()->get_target_data( state->target )->debuffs.deathstalkers_mark->check() )
      {
        p()->active.deathstalker.hunt_them_down->execute_on_target( state->target );
      }
    }

    if ( p()->talent.outlaw.zero_in->ok() && state->result == RESULT_CRIT )
    {
      if ( state->action->weapon->type == WEAPON_DAGGER )
      {
        double chance = p()->talent.outlaw.zero_in->effectN( 2 ).percent();
        if ( p()->rng().roll( chance ) )
          return;
      }
      p()->buffs.zero_in->trigger();
    }
  }

  double composite_target_multiplier( player_t* target ) const override
  {
    double m = rogue_attack_t::composite_target_multiplier( target );

    m *= td( target )->debuffs.fazed->stack_value_auto_attack();

    if ( p()->set_bonuses.mid2_assassination_4pc->ok() )
    {
      m *= 1.0 + p()->set_bonuses.mid2_assassination_4pc->effectN( 2 ).percent() * td( target )->debuffs.amplifying_poison->check();
    }

    return m;
  }

  double composite_crit_chance() const override
  {
    double c = rogue_attack_t::composite_crit_chance();

    if ( p()->legendary.master_assassins_mark )
    {
      c += p()->buffs.master_assassins_mark->value();
      c += p()->buffs.master_assassins_mark_aura->value();
    }

    return c;
  }

  double action_multiplier() const override
  {
    double m = rogue_attack_t::action_multiplier();

    // Registered Damage Buffs
    for ( auto damage_buff : auto_attack_damage_buffs )
      m *= damage_buff->is_stacking ? damage_buff->stack_value_auto_attack() : damage_buff->value_auto_attack();

    return m;
  }

  bool procs_poison() const override
  { return true; }

  bool procs_main_gauche() const override
  { return weapon->slot == SLOT_MAIN_HAND; }

  bool procs_blade_flurry() const override
  { return true; }

  bool procs_nimble_flurry() const override
  { return true; }
};

// Auto Attack ==============================================================

struct auto_melee_attack_t : public action_t
{
  int sync_weapons;

  auto_melee_attack_t( rogue_t* p, util::string_view options_str ) :
    action_t( ACTION_OTHER, "auto_attack", p ),
    sync_weapons( 0 )
  {
    trigger_gcd = timespan_t::zero();
    name_str_reporting = "Auto Attack";

    add_option( opt_bool( "sync_weapons", sync_weapons ) );
    parse_options( options_str );

    if ( p -> main_hand_weapon.type == WEAPON_NONE )
    {
      background = true;
      return;
    }

    p->melee_main_hand = debug_cast<melee_t*>( p->find_action( "auto_attack_mh" ) );
    if ( !p->melee_main_hand )
      p->melee_main_hand = new melee_t( "auto_attack_mh", "Auto Attack (Main Hand)", p, sync_weapons );

    add_child( p->melee_main_hand );

    p->main_hand_attack = p->melee_main_hand;
    p->main_hand_attack->weapon = &( p->main_hand_weapon );
    p->main_hand_attack->base_execute_time = p->main_hand_weapon.swing_time;

    if ( p->off_hand_weapon.type != WEAPON_NONE )
    {
      p->melee_off_hand = debug_cast<melee_t*>( p->find_action( "auto_attack_oh" ) );
      if ( !p->melee_off_hand )
        p->melee_off_hand = new melee_t( "auto_attack_oh", "Auto Attack (Off Hand)", p, sync_weapons );

      add_child( p->melee_off_hand );

      p->off_hand_attack = p->melee_off_hand;
      p->off_hand_attack->weapon = &( p->off_hand_weapon );
      p->off_hand_attack->base_execute_time = p->off_hand_weapon.swing_time;
      p->off_hand_attack->id = 1;
    }
  }

  void execute() override
  {
    stats->add_execute( 0_ms, target ); // log AA timer resets

    player->main_hand_attack->schedule_execute();

    if ( player->off_hand_attack )
      player->off_hand_attack->schedule_execute();
  }

  bool ready() override
  {
    if ( player->is_moving() )
      return false;

    return ( player->main_hand_attack->execute_event == nullptr ); // not swinging
  }
};

// Adrenaline Rush ==========================================================

struct adrenaline_rush_t : public rogue_spell_t
{
  timespan_t precombat_seconds;

  adrenaline_rush_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_spell_t( name, p, p->talent.outlaw.adrenaline_rush ),
    precombat_seconds( 0_s )
  {
    add_option( opt_timespan( "precombat_seconds", precombat_seconds ) );
    parse_options( options_str );

    harmful = false;
    set_target( p );
  }

  void execute() override
  {
    rogue_spell_t::execute();

    // 2020-12-02 - Using over Celerity proc'ed AR does not extend but applies base duration.
    p()->buffs.adrenaline_rush->expire();
    p()->buffs.adrenaline_rush->trigger();

    // Legacy Azerite: Brigand's Blitz ramps for as long as Adrenaline Rush runs.
    if ( p()->azerite.brigands_blitz.ok() )
      p()->buffs.brigands_blitz_driver->trigger();
    p()->buffs.loaded_dice->trigger();

    if ( precombat_seconds > 0_s && !p()->in_combat )
    {
      p()->cooldowns.adrenaline_rush->adjust( -precombat_seconds, false );
      p()->buffs.adrenaline_rush->extend_duration( -precombat_seconds );
      p()->buffs.loaded_dice->extend_duration( -precombat_seconds );
    }

    trigger_fatebound_edge_case( execute_state );
    trigger_supercharger();
    p()->buffs.cloud_cover->trigger();
  }
};

// Ambush ===================================================================

struct ambush_t : public rogue_attack_t
{
  ambush_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spell.ambush, options_str )
  {
    affected_by.mid1_assassination_4pc = true;
  }

  void execute() override
  {
    rogue_attack_t::execute();
    trigger_blindside( execute_state );
    p()->buffs.mid2_outlaw_4pc->trigger();
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );

    if ( !is_secondary_action() )
    {
      trigger_unseen_blade( state );
    }

    if ( p()->talent.outlaw.hidden_opportunity->ok() )
    {
      trigger_opportunity( state, nullptr, p()->talent.outlaw.hidden_opportunity->effectN( 1 ).percent() );
    }

    // BracketSim legacy compatibility: Count the Odds (conduit 244).
    this->trigger_legacy_count_the_odds( state );
  }

  bool procs_main_gauche() const override
  { return true; }

  bool procs_blade_flurry() const override
  { return true; }

  bool procs_deal_fate() const override
  { return true; }
};

// Shadow Clone Attacks =====================================================

struct shadow_clone_t : public rogue_attack_t
{
  bool trigger_ancient_arts;

  shadow_clone_t( util::string_view name, rogue_t* p, const spell_data_t* s, bool trigger_ancient_arts = true ) :
    rogue_attack_t( name, p, s ),
    trigger_ancient_arts( !p->bugs || trigger_ancient_arts )
  {
    base_multiplier = 0.5; // All current triggers default to half damage
    affected_by.mid1_subtlety_2pc = true;
  }

  double combo_point_da_multiplier( const action_state_t* s ) const override
  {
    const int cp = cast_state( s )->get_combo_points();
    if ( cp > 0 )
    {
      return static_cast<double>( cp );
    }
    
    return 1.0;
  }

  void execute() override
  {
    rogue_attack_t::execute();

    // 2026-05-08 -- Some clones do not trigger Ancient Arts 2, such as Weaponmaster and Tornado
    if ( trigger_ancient_arts && p()->talent.subtlety.ancient_arts_2->ok() &&
         rng().roll( p()->talent.subtlety.ancient_arts_2->effectN( 1 ).percent() ) )
    {
      trigger_shadow_techniques_buff( execute_state );
    }
  }

  bool procs_cold_blood( const action_state_t* s ) const override
  {
    return cast_state( s )->get_combo_points() == 0;
  }

  // 2026-12-16 -- Eviscerate Apex clone does not appear to proc this, including Coup de Grace
  bool procs_danse_macabre() const override
  { return !p()->bugs || data().id() != p()->spec.shadow_clone_eviscerate_attack->id(); }
};

// Lashe Macabre ============================================================

struct lashe_macabre_t : public rogue_attack_t
{
  lashe_macabre_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spec.lashe_macabre_attack )
  {
  }
};

// Lingering Shadow =========================================================

struct lingering_shadow_t : public rogue_attack_t
{
  lingering_shadow_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spec.lingering_shadow_attack )
  {
    base_dd_min = base_dd_max = 1; // Override from 0 for snapshot_flags
    callbacks = false;
    affected_by.residual_shadow_multiplier = true;
  }

  bool procs_shadow_blades_damage() const override
  { return false; }
};

// Backstab =================================================================

struct backstab_t : public rogue_attack_t
{
  backstab_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spec.backstab, options_str )
  {
    affected_by.lingering_shadow.direct = true;
  }

  // Legacy Azerite: Inevitability
  double bonus_da( const action_state_t* state ) const override
  {
    double b = rogue_attack_t::bonus_da( state );
    b += p()->azerite.inevitability.value( 3 );
    return b;
  }

  void init() override
  {
    rogue_attack_t::init();

    if ( !is_secondary_action() && !p()->talent.subtlety.gloomblade->ok() )
    {
      add_child( p()->active.echoing_reprimand );
      add_child( p()->active.shadow_clone_attack.weaponmaster.backstab );
    }
  }

  double composite_da_multiplier( const action_state_t* state ) const override
  {
    double m = rogue_attack_t::composite_da_multiplier( state );

    if ( p()->position() == POSITION_BACK )
    {
      m *= 1.0 + data().effectN( 4 ).percent();
    }

    // BracketSim legacy compatibility: Perforated Veins (conduit 248).
    m *= 1.0 + p()->buffs.legacy_perforated_veins->check_stack_value();

    return m;
  }

  void execute() override
  {
    rogue_attack_t::execute();
    if ( !is_secondary_action() )
      p()->buffs.legacy_perforated_veins->expire();

    // Legacy Azerite: Perforate rewards hitting from behind.
    if ( p()->azerite.perforate.ok() && p()->position() == POSITION_BACK )
    {
      p()->buffs.perforate->trigger();
      p()->cooldowns.shadow_blades->adjust( -p()->azerite.perforate.spell_ref().effectN( 2 ).time_value(), false );
    }
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );

    trigger_unseen_blade( state );
    trigger_weaponmaster( state, p()->active.shadow_clone_attack.weaponmaster.backstab );
    trigger_echoing_reprimand( state );

    if ( state->result == RESULT_CRIT && p()->talent.subtlety.improved_backstab->ok() && p()->position() == POSITION_BACK )
    {
      timespan_t duration = timespan_t::from_seconds( p()->talent.subtlety.improved_backstab->effectN( 1 ).base_value() );
      trigger_find_weakness( state, duration );
    }
  }

  bool verify_actor_spec() const override
  {
    if ( p()->talent.subtlety.gloomblade->ok() )
      return false;

    return rogue_attack_t::verify_actor_spec();
  }

  rogue_attack_t* shadow_clone_attack() const override
  { return p()->active.shadow_clone_attack.backstab; }
};

// Dispatch =================================================================

struct dispatch_t: public rogue_attack_t
{
  dispatch_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spec.dispatch, options_str )
  {
    affected_by.delivered_doom = true;
    add_child( p->active.scoundrel_strike.dispatch );
  }

  void execute() override
  {
    rogue_attack_t::execute();

    if ( !is_secondary_action() )
    {
      trigger_restless_blades( execute_state );
      trigger_hand_of_fate( execute_state, true );

      if ( p()->talent.fatebound.overflowing_purse->ok() )
      {
        unsigned int num_coins = as<int>( p()->talent.fatebound.overflowing_purse->effectN( 1 ).base_value() );
        if ( p()->rng().roll( p()->talent.fatebound.overflowing_purse->effectN( 2 ).percent() ) )
        {
          for ( unsigned i = 1; i < num_coins; i++ )
          {
            trigger_hand_of_fate( execute_state, true, 200_ms * i );
          }
        }
      }
    }

    trigger_cut_to_the_chase( execute_state );
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );
    trigger_palmed_bullets( state );
    trigger_scoundrel_strike( state, p()->active.scoundrel_strike.dispatch );

    // BracketSim legacy compatibility: Count the Odds (conduit 244).
    this->trigger_legacy_count_the_odds( state );
  }

  bool ready() override
  {
    if ( p()->talent.trickster.coup_de_grace->ok() && p()->buffs.escalating_blade->at_max_stacks() )
      return false;

    return rogue_attack_t::ready();
  }

  bool procs_main_gauche() const override
  { return true; }

  bool procs_blade_flurry() const override
  { return true; }
};

// Between the Eyes =========================================================

struct between_the_eyes_t : public rogue_attack_t
{
  between_the_eyes_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spec.between_the_eyes, options_str )
  {
    ap_type = attack_power_type::WEAPON_BOTH;
    affected_by.delivered_doom = true;
  }

  double cost_pct_multiplier() const override
  {
    double c = rogue_attack_t::cost_pct_multiplier();

    c *= 1.0 + p()->buffs.gravedigger->check_value();

    return c;
  }

  // BracketSim legacy compatibility: Ace Up Your Sleeve adds flat damage; the
  // combo point multiplier is applied to it afterwards.
  double bonus_da( const action_state_t* state ) const override
  {
    double b = rogue_attack_t::bonus_da( state );

    if ( p()->azerite.ace_up_your_sleeve.ok() )
      b += p()->azerite.ace_up_your_sleeve.value();

    return b;
  }

  timespan_t buff_duration( action_state_t* state )
  {
    // 2026-01-04 -- Buff duration formula updated from 3x CP spend to 2s base + 2s per CP
    const int cp_spend = cast_state( state )->get_combo_points();
    const timespan_t buff_duration = data().duration() * ( cp_spend + 1 );
    return buff_duration;
  }

  void snapshot_internal( action_state_t* s, unsigned flags, result_amount_type rt ) override
  {
    // 2026-12-14 -- Testing shows Gravedigger stacks are applied pre-damage and are self-affecting
    if ( result_is_hit( s->result ) && p()->talent.outlaw.gravedigger_1->ok() &&
         rng().roll( p()->talent.outlaw.gravedigger_1->effectN( 1 ).percent() ) )
    {
      p()->buffs.between_the_eyes->trigger( buff_duration( s ) );
    }

    rogue_attack_t::snapshot_internal( s, flags, rt );
  }

  void execute() override
  {
    rogue_attack_t::execute();

    trigger_restless_blades( execute_state );
    trigger_hand_of_fate( execute_state );

    // BracketSim legacy compatibility: Between the Eyes banks a Deadshot charge.
    if ( result_is_hit( execute_state->result ) )
      p()->buffs.deadshot->trigger();

    // BracketSim legacy compatibility: Ace Up Your Sleeve also rolls per combo
    // point spent for a burst of extra combo points.
    if ( p()->azerite.ace_up_your_sleeve.ok() && result_is_hit( execute_state->result ) )
    {
      const auto ace_state = cast_state( execute_state );
      if ( rng().roll( ace_state->get_combo_points() *
                       p()->azerite.ace_up_your_sleeve.spell_ref().effectN( 2 ).percent() ) )
      {
        trigger_combo_point_gain(
          as<int>( p()->azerite.ace_up_your_sleeve.spell_ref().effectN( 3 ).base_value() ),
          p()->gains.legacy_ace_up_your_sleeve );
      }
    }

    if ( result_is_hit( execute_state->result ) )
    {
      const auto rs = cast_state( execute_state );
      p()->buffs.between_the_eyes->trigger( buff_duration( execute_state ) );

      if ( p()->legendary.greenskins_wickers &&
           rng().roll( rs->get_combo_points( true ) * p()->find_spell( 340085 )->effectN( 1 ).percent() ) )
      {
        p()->buffs.greenskins_wickers->trigger();
      }

      if ( p()->talent.outlaw.ace_up_your_sleeve->ok() )
      {
        const int cp_spend = cast_state( execute_state )->get_combo_points();
        if ( rng().roll( p()->talent.outlaw.ace_up_your_sleeve->effectN( 1 ).percent() * cp_spend ) )
        {
          trigger_combo_point_gain( as<int>( p()->spec.ace_up_your_sleeve_energize->effectN( 1 ).base_value() ),
                                    p()->gains.ace_up_your_sleeve );
          p()->cooldowns.between_the_eyes->reset( true );
        }
      }

      if ( p()->buffs.gravedigger->up() )
      {
        trigger_combo_point_gain( as<int>( p()->spec.gravedigger_energize->effectN( 1 ).base_value() ),
                                  p()->gains.gravedigger );
        p()->cooldowns.between_the_eyes->reset( false );
        p()->buffs.palmed_bullets->decrement( p()->spec.palmed_bullets_buff->effectN( 1 ).misc_value2() );
      }
    }

    p()->buffs.zero_in->expire();
    p()->buffs.gravedigger->expire();

    if ( p()->is_ptr() )
    {
      trigger_cut_to_the_chase( execute_state );
    }
  }

  bool procs_poison() const override
  { return true; }

  bool procs_blade_flurry() const override
  { return true; }
};

// Blade Flurry =============================================================

struct blade_flurry_attack_t : public rogue_attack_t
{
  blade_flurry_attack_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spec.blade_flurry_attack )
  {
    radius = 5;
    range = -1.0;
    aoe = p->is_ptr() ? -1 : static_cast<int>( p->spec.blade_flurry->effectN( 3 ).base_value() +
                                               p->talent.outlaw.dancing_steel->effectN( 3 ).base_value() );
    target_filter_callback = secondary_targets_only();
    affected_by.fazed_damage = !p->is_ptr(); // Not in spell data, scripted fix on 2025-04-30
  }

  double composite_aoe_multiplier( const action_state_t* state ) const override
  {
    double m = rogue_attack_t::composite_aoe_multiplier( state );

    // Active Blade Flurry counts the main target towards the softcap, so the softcap multiplier
    // is manually set here with an additional target instead of through reduced_aoe_targets
    const double softcap_targets = ( p()->spec.blade_flurry->effectN( 3 ).base_value() );
    const int total_targets = state->n_targets + 1;

    if ( p()->is_ptr() && total_targets > softcap_targets )
    {
      m *= std::sqrt( softcap_targets / total_targets );
    }

    return m;
  }

  void init() override
  {
    rogue_attack_t::init();
    
    if ( p()->is_ptr() )
      snapshot_flags &= STATE_TGT_MUL_DA;
    else
      snapshot_flags |= STATE_TGT_MUL_DA;
  }

  bool procs_poison() const override
  { return true; }
};

struct blade_flurry_t : public rogue_attack_t
{
  struct blade_flurry_instant_attack_t : public rogue_attack_t
  {
    blade_flurry_instant_attack_t( util::string_view name, rogue_t* p ) :
      rogue_attack_t( name, p, p->spec.blade_flurry_instant_attack )
    {
      range = -1.0;

      if ( p->is_ptr() )
      {
        aoe = -1;
        reduced_aoe_targets = static_cast<int>( p->spec.blade_flurry->effectN( 3 ).base_value() );
      }

      if ( p->talent.outlaw.deft_maneuvers->ok() )
      {
        energize_type = action_energize::PER_HIT;
        energize_resource = RESOURCE_COMBO_POINT;
        energize_amount = 1;
      }
    }

    double composite_da_multiplier( const action_state_t* state ) const override
    {
      double m = rogue_attack_t::composite_da_multiplier( state );

      if ( p()->talent.trickster.nimble_flurry->ok() && p()->buffs.flawless_form->check() )
      {
        m *= 1.0 + p()->spell.flawless_form_buff->effectN( 3 ).percent();
      }

      if ( p()->is_ptr() && p()->talent.outlaw.precise_cuts->ok() )
      {
        const auto num_targets = as<int>( target_list().size() );
        if ( num_targets <= p()->talent.outlaw.precise_cuts->effectN( 2 ).base_value() )
        {
          m *= 1.0 + p()->talent.outlaw.precise_cuts->effectN( 1 ).percent();
        }
      }

      return m;
    }
  };

  blade_flurry_instant_attack_t* instant_attack;
  timespan_t precombat_seconds;

  blade_flurry_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spec.blade_flurry ),
    instant_attack( nullptr ),
    precombat_seconds( timespan_t::zero() )
  {
    add_option( opt_timespan( "precombat_seconds", precombat_seconds ) );
    parse_options( options_str );
    harmful = false;
    set_target( p ); // Does not require a target to use

    if ( p->spec.blade_flurry_attack->ok() )
    {
      add_child( p->active.blade_flurry );
    }

    if ( p->spec.blade_flurry_instant_attack->ok() )
    {
      instant_attack = p->get_background_action<blade_flurry_instant_attack_t>( "blade_flurry_instant_attack" );
      add_child( instant_attack );
    }
  }

  void execute() override
  {
    if ( precombat_seconds > timespan_t::zero() && !p()->in_combat )
    {
      p()->cooldowns.blade_flurry->adjust( -precombat_seconds, false );
    }

    timespan_t d = p()->buffs.blade_flurry->buff_duration();
    if ( precombat_seconds > timespan_t::zero() && !p()->in_combat )
      d -= precombat_seconds;

    rogue_attack_t::execute();
    p()->buffs.blade_flurry->trigger( d );

    // Don't trigger the attack if there are no targets to avoid breaking Stealth
    // Set target to invalidate the target cache prior to checking the list size
    if ( instant_attack && precombat_seconds <= timespan_t::zero() )
    {
      instant_attack->set_target( player->target );
      if ( !instant_attack->target_list().empty() )
        instant_attack->execute();
    }
  }

  double cost_flat_modifier() const override
  {
    double c = rogue_attack_t::cost_flat_modifier();

    if ( p()->talent.outlaw.deft_maneuvers->ok() )
    {
      c += std::min( instant_attack->target_list().size() * p()->talent.outlaw.deft_maneuvers->effectN( 3 ).base_value(), 
                                                            p()->talent.outlaw.deft_maneuvers->effectN( 4 ).base_value() );
    }

    return c;
  }

  bool breaks_stealth() const override
  { return false; }
};

// Blade Rush ===============================================================

struct blade_rush_t : public rogue_attack_t
{
  struct blade_rush_attack_t : public rogue_attack_t
  {
    blade_rush_attack_t( util::string_view name, rogue_t* p ) :
      rogue_attack_t( name, p, p->spec.blade_rush_attack )
    {
      dual = true;
      aoe = -1;
      reduced_aoe_targets = data().effectN( 3 ).base_value();
    }

    void execute() override
    {
      rogue_attack_t::execute();
      p()->buffs.blade_rush->trigger();
    }

    void impact( action_state_t* state ) override
    {
      rogue_attack_t::impact( state );
      p()->buffs.mid1_outlaw_4pc->trigger();
    }

    double composite_da_multiplier( const action_state_t* state ) const override
    {
      double m = rogue_attack_t::composite_da_multiplier( state );

      if ( state->target == state->action->target )
        m *= data().effectN( 2 ).percent();
      else if ( p()->buffs.blade_flurry->up() )
        m *= 1.0 + p()->talent.outlaw.blade_rush->effectN( 1 ).percent();

      return m;
    }

    bool procs_main_gauche() const override
    { return true; }
  };

  blade_rush_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->talent.outlaw.blade_rush, options_str )
  {
    execute_action = p->get_background_action<blade_rush_attack_t>( "blade_rush_attack" );
    execute_action->stats = stats;
  }
};

// Crimson Tempest ==========================================================

struct crimson_tempest_t : public rogue_attack_t
{
  crimson_tempest_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->talent.assassination.crimson_tempest, options_str )
  {
    aoe = -1;
    reduced_aoe_targets = data().effectN( 4 ).base_value();

    if ( p->talent.deathstalker.follow_the_blood->ok() )
    {
      affected_by.follow_the_blood.direct = true;
    }
  }

  void clone_dot( std::function<dot_t*( rogue_td_t* )> dot_selector, bool /* internal_bleeding */ = false )
  {
    std::vector<player_t*> tl = target_list();
    size_t num_copies = std::min( tl.size(), as<size_t>( data().effectN( 2 ).base_value() ) );

    range::sort( tl, [ this, dot_selector ]( player_t* l, player_t* r ) {
      dot_t* ld = dot_selector( td( l ) );
      dot_t* rd = dot_selector( td( r ) );
      // Sort equal remains by last refreshed time
      if ( ld->remains() == rd->remains() )
        if ( ld->end_event && rd->end_event )
          return ld->end_event->id < rd->end_event->id;
        else
          return l < r; // Fallback to target pointer
      else
        return ld->remains() < rd->remains();
    } );

    for ( size_t i = 0; i < num_copies; ++i )
    {
      auto source_dot = dot_selector( td( tl.back() ) );
      auto target_dot = dot_selector( td( tl[ i ] ) );

      if ( source_dot == target_dot )
        continue;

      // 2026-04-08 -- DoTs still apply even if the source and target remains are equal, relevant for Internal Bleeding
      if ( !source_dot->is_ticking() || source_dot->remains() < target_dot->remains() )
        break;

      if ( target_dot->is_ticking() )
      {
        // Copies state and duration, does not change tick time
        source_dot->copy( tl[ i ], DOT_COPY_CLONE_NO_REFRESH );
      }
      else
      {
        // State and duration is copied initially, but tick time is not
        source_dot->copy( tl[ i ], DOT_COPY_START );
      }

      p()->sim->print_log( "{} {} cloning {} from {} to {} with remains={:.3f}",
                           *p(), *this, *source_dot, *tl.back(), *tl[ i ], source_dot->remains().total_seconds() );
    }
  }

  void execute() override
  {
    rogue_attack_t::execute();

    if ( target_list().size() > 1 )
    {
      clone_dot( []( rogue_td_t* td ) { return td->dots.rupture; }, true );
      clone_dot( []( rogue_td_t* td ) { return td->dots.garrote; } );
      trigger_scent_of_blood(); // Force recalculate since no Rupture actions are triggered
    }
  }

  std::unique_ptr<expr_t> create_expression( util::string_view name ) override
  {
    if ( util::str_in_str_ci( name, "spread_duration" ) )
    {
      struct max_spread_duration_expr_t : public expr_t
      {
        crimson_tempest_t* crimson_tempest;
        const std::vector<std::function<const dot_t* ( rogue_td_t* )>> dot_selectors;

        max_spread_duration_expr_t( crimson_tempest_t* a, std::vector<std::function<const dot_t* ( rogue_td_t* )>> dot_selectors ) :
          expr_t( "max_spread_duration" ),
          crimson_tempest( a ),
          dot_selectors( dot_selectors )
        {}

        double evaluate() override
        {
          std::vector<player_t*> tl = crimson_tempest->target_list();
          if ( tl.size() <= 1 )
            return 0;

          std::vector<timespan_t> min_values, max_values;
          for ( size_t i = 0; i < tl.size(); ++i )
          {
            auto target_data = crimson_tempest->td( tl[ i ] );
            for ( size_t j = 0; j < dot_selectors.size(); ++j )
            {
              timespan_t curr_remains = dot_selectors[ j ]( target_data )->remains();
              if ( i == 0 )
              {
                min_values.emplace_back( curr_remains );
                max_values.emplace_back( curr_remains );
              }
              else
              {
                min_values[ j ] = std::min( min_values[ j ], curr_remains );
                max_values[ j ] = std::max( max_values[ j ], curr_remains );
              }
            }
          }

          double max_refresh_value = 0;
          for ( size_t i = 0; i < dot_selectors.size(); ++i )
          {
            max_refresh_value = std::max( max_refresh_value, ( max_values[ i ] - min_values[ i ] ).total_seconds() );
          }
          return max_refresh_value;
        }
      };

      std::vector<std::function<const dot_t* ( rogue_td_t* )>> selectors;
      if ( util::str_compare_ci( name, "max_rupture_spread_duration" ) )
        selectors = { []( rogue_td_t* td ) { return td->dots.rupture; } };
      else if ( util::str_compare_ci( name, "max_garrote_spread_duration" ) )
        selectors = { []( rogue_td_t* td ) { return td->dots.garrote; } };
      else
        selectors = { []( rogue_td_t* td ) { return td->dots.rupture; },
                      []( rogue_td_t* td ) { return td->dots.garrote; } };

      return std::make_unique<max_spread_duration_expr_t>( this, selectors );
    }

    return rogue_attack_t::create_expression( name );
  }
};

// Deathmark ================================================================

struct deathmark_t : public rogue_attack_t
{
  deathmark_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->talent.assassination.deathmark, options_str )
  {
  }

  void tick( dot_t* d ) override
  {
    rogue_attack_t::tick( d );
    gain_energize_resource( RESOURCE_ENERGY, data().effectN( 3 ).base_value() / d->num_ticks(), gain );
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );

    td( state->target )->debuffs.deathmark->trigger();
    p()->buffs.finish_the_job->trigger();

    // Legacy Azerite: Nothing Personal. Battle for Azeroth hung this off
    // Vendetta, which Deathmark replaced.
    if ( p()->azerite.nothing_personal.ok() )
    {
      p()->buffs.nothing_personal->trigger( 1, buff_t::DEFAULT_VALUE(), -1.0, data().duration() );
      if ( p()->active.legacy_nothing_personal )
        p()->active.legacy_nothing_personal->execute_on_target( state->target );
    }

    trigger_fatebound_edge_case( state );
  }

  void last_tick( dot_t* d ) override
  {
    rogue_attack_t::last_tick( d );

    p()->buffs.lingering_darkness->trigger();
  }
};

// Detection ================================================================

// This ability does nothing but for some odd reasons throughout the history of Rogue spaghetti, we may want to look at using it. So, let's support it.
struct detection_t : public rogue_spell_t
{
  detection_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_spell_t( name, p, p->spell.detection, options_str )
  {
    min_gcd = 750_ms; // Force 750ms min gcd because rogue player base has a 1s min.
    harmful = false;
    set_target( p );
  }
};

// Distract =================================================================

struct distract_t : public rogue_spell_t
{
  distract_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_spell_t( name, p, p->spell.distract, options_str)
  {
    harmful = false;
    set_target( p );
  }
};

// Envenom ==================================================================

struct envenom_t : public rogue_attack_t
{
  envenom_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spec.envenom, options_str )
  {
    dot_duration = timespan_t::zero();
    affected_by.lethal_dose = false;
    // Historical behaviour: Envenom itself is not a Poison or a Bleed, so
    // Zoldyck Insignia never applied to it.
    affected_by.legacy_zoldyck_insignia = false;
    affected_by.darkest_night = affected_by.darkest_night_crit = true;
    affected_by.delivered_doom = true;

    add_child( p->active.poison_bomb );
  }

  // BracketSim legacy (25 Nov 2026 audit #44): Doomblade effect 2 - Envenom +5% for each bleed on the target (9.2.7
  // sc_rogue.cpp:2862-2876: Garrote, Rupture, Crimson Tempest, Internal Bleeding, Mutilated Flesh, Serrated Bone Spike).
  double composite_target_multiplier( player_t* t ) const override
  {
    double m = rogue_attack_t::composite_target_multiplier( t );
    if ( p()->legendary.doomblade )
    {
      rogue_td_t* tdata = td( t );
      int n = tdata->dots.garrote->is_ticking() + tdata->dots.rupture->is_ticking() +
              tdata->dots.internal_bleeding->is_ticking() + tdata->dots.mutilated_flesh->is_ticking();
      if ( dot_t* d = t->find_dot( "crimson_tempest", player ) )
        n += d->is_ticking();
      if ( dot_t* d = t->find_dot( "serrated_bone_spike_dot", player ) )
        n += d->is_ticking();
      double per = p()->find_spell( 340082 )->effectN( 2 ).percent();
      m *= 1.0 + ( per > 0 ? per : 0.05 ) * n;
    }
    return m;
  }
  
  double composite_da_multiplier( const action_state_t* state ) const override
  {
    double m = rogue_attack_t::composite_da_multiplier( state );

    if ( p()->talent.assassination.rapid_injection->ok() && p()->buffs.envenom->check() )
    {
      m *= 1.0 + p()->talent.assassination.rapid_injection->effectN( 1 ).percent() * p()->buffs.envenom->check();
    }

    // 2024-09-04 -- Although logically a target modifier, the mechanic is such that it consumes stacks on the target
    //               to deal increased base damage, rather than causing the target to take additional damage.
    if ( p()->talent.assassination.amplifying_poison->ok() )
    {
      const int consume_stacks = as<int>( p()->talent.assassination.amplifying_poison->effectN( 2 ).base_value() );
      rogue_td_t* tdata = td( state->target );

      if ( tdata->debuffs.amplifying_poison->stack() >= consume_stacks )
      {
        m *= 1.0 + p()->talent.assassination.amplifying_poison->effectN( 1 ).percent();
      }
    }

    return m;
  }

  void snapshot_internal( action_state_t* s, unsigned flags, result_amount_type rt ) override
  {
    rogue_attack_t::snapshot_internal( s, flags, rt );

    // 2025-04-25 -- Consume Amplifying Poison prior to trigger_poison in schedule_travel
    //               This prevents a case where we could consume stacks generated prior to impact
    // TOCHECK -- If this consumes on when dodged/parried
    if ( p()->talent.assassination.amplifying_poison->ok() )
    {
      const int consume_stacks = as<int>( p()->talent.assassination.amplifying_poison->effectN( 2 ).base_value() );
      rogue_td_t* tdata = td( target );

      if ( tdata->debuffs.amplifying_poison->stack() >= consume_stacks )
      {
        tdata->debuffs.amplifying_poison->decrement( consume_stacks );
        p()->procs.amplifying_poison_consumed->occur();
      }
    }

    // Rapid Injection proc-based benefit tracking
    if ( p()->talent.assassination.rapid_injection->ok() && p()->buffs.envenom->check() )
    {
      p()->procs.rapid_injection_applied->occur();
    }
  }

  // BracketSim legacy compatibility: Twist the Knife adds flat Envenom damage.
  // The combo point multiplier is applied to this afterwards, as it was in
  // Battle for Azeroth.
  double bonus_da( const action_state_t* s ) const override
  {
    double b = rogue_attack_t::bonus_da( s );

    if ( p()->azerite.twist_the_knife.ok() )
      b += p()->azerite.twist_the_knife.value();

    return b;
  }

  void execute() override
  {
    rogue_attack_t::execute();

    trigger_poison_bomb( execute_state );
    trigger_hand_of_fate( execute_state, true );

    // BracketSim legacy compatibility: Dashing Scoundrel rides the Envenom
    // window, which is where the poison crit bonus applies.
    p()->buffs.legacy_dashing_scoundrel->trigger();

    if ( p()->talent.fatebound.overflowing_purse->ok() )
    {
      unsigned int num_coins = as<int>( p()->talent.fatebound.overflowing_purse->effectN( 1 ).base_value() );
      if ( p()->rng().roll( p()->talent.fatebound.overflowing_purse->effectN( 3 ).percent() ) )
      {
        for ( unsigned i = 1; i < num_coins; i++ )
        {
          trigger_hand_of_fate( execute_state, true, 200_ms * i );
        }
      }
    }

    // PTR TOCHECK -- Does this work with Supercharger correctly?
    if( p()->set_bonuses.mid3_assassination_4pc->ok() &&
        p()->rng().roll( p()->set_bonuses.mid3_assassination_4pc->effectN( 1 ).percent() *
                         cast_state( execute_state )->get_combo_points() ))
    {
      p()->cooldowns.shiv->reset( true );
    }
  }

  void impact( action_state_t* state ) override
  {
    // Trigger Envenom buff before impact() so that poison procs from Envenom itself benefit
    // 2023-10-05 -- Envenom spell no longer has a base 1s duration, hard code for now
    timespan_t envenom_duration = ( 1_s * cast_state( state )->get_combo_points() );

    if ( p()->talent.assassination.unstable_toxin->ok() )
    {
      envenom_duration += p()->talent.assassination.unstable_toxin->effectN( 2 ).time_value();
    }

    // BracketSim legacy compatibility: Twist the Knife stretches the Envenom
    // buff when the finisher crits.
    if ( p()->azerite.twist_the_knife.ok() && state->result == RESULT_CRIT )
      envenom_duration += p()->azerite.twist_the_knife.spell_ref().effectN( 2 ).time_value();

    if ( p()->talent.assassination.implacable_1->ok() )
    {
      double energy_regen = cast_state( state )->get_combo_points() * p()->spec.implacable_energize->effectN( 1 ).resource();
      p()->resource_gain( RESOURCE_ENERGY, energy_regen, p()->gains.implacable, this );
    }

    if ( p()->buffs.envenom->check() )
    {
      if ( p()->talent.assassination.poisoners_drive->ok() )
      {
        // Needs to be delayed as consume_resource for finishers doesn't trigger until post-impact
        make_event( *p()->sim, [ this ] {
          trigger_combo_point_gain( as<int>( p()->spec.poisoners_drive_energize->effectN( 1 ).base_value() ),
                                    p()->gains.poisoners_drive );
        } );
      }

      if ( p()->talent.assassination.inspiring_strike->ok() )
      {
        p()->buffs.inspiring_strike->trigger( envenom_duration );
      }
    }

    p()->buffs.envenom->trigger( envenom_duration );

    if ( p()->set_bonuses.mid2_assassination_2pc->ok() )
    {
      p()->buffs.mid2_assassination_2pc->trigger( envenom_duration );
    }

    trigger_caustic_spatter_debuff( state ); // Appears to be before impact and poisons

    rogue_attack_t::impact( state );

    trigger_cut_to_the_chase( state );
  }
};

// Eviscerate ===============================================================

// BracketSim legacy compatibility: Finality (Shadowlands runeforge). Each of
// the three finishers banks a bonus for the next use of that same finisher.
struct eviscerate_t : public rogue_attack_t
{
  struct eviscerate_bonus_t : public rogue_attack_t
  {
    eviscerate_bonus_t( util::string_view name, rogue_t* p ) :
      rogue_attack_t( name, p, p->spec.eviscerate_shadow_attack )
    {
      affected_by.darkest_night = affected_by.darkest_night_crit = true;
      affected_by.lingering_shadow.direct = p->set_bonuses.mid2_subtlety_4pc->ok();
      affected_by.lingering_shadow.direct_percent = p->set_bonuses.mid2_subtlety_4pc->effectN( 1 ).percent();
      affected_by.mid1_subtlety_2pc = true;

      if ( p->talent.subtlety.shadowed_finishers->ok() )
      {
        // Spell has the full damage coefficient and is modified via talent scripting
        base_multiplier *= p->talent.subtlety.shadowed_finishers->effectN( 1 ).percent();
      }
    }

    double combo_point_da_multiplier( const action_state_t* state ) const override
    {
      return static_cast<double>( cast_state( state )->get_combo_points() );
    }
  };

  eviscerate_bonus_t* bonus_attack;

  eviscerate_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ):
    rogue_attack_t( name, p, p->spec.eviscerate, options_str ),
    bonus_attack( nullptr )
  {
    affected_by.darkest_night = affected_by.darkest_night_crit = true;
    affected_by.lingering_shadow.direct = p->set_bonuses.mid2_subtlety_4pc->ok();
    affected_by.lingering_shadow.direct_percent = p->set_bonuses.mid2_subtlety_4pc->effectN( 1 ).percent();

    if ( p->talent.subtlety.shadowed_finishers->ok() )
    {
      bonus_attack = p->get_secondary_trigger_action<eviscerate_bonus_t>(
        secondary_trigger::SHADOWED_FINISHERS, "eviscerate_bonus" );
      add_child( bonus_attack );
    }
  }

  // Legacy Azerite: Night's Vengeance - "Rupture increases the damage of your next
  // Eviscerate by $s1 per combo point" (the combo point multiplier applies to it).
  double bonus_da( const action_state_t* s ) const override
  {
    return rogue_attack_t::bonus_da( s ) + p()->buffs.nights_vengeance->stack_value();
  }

  void execute() override
  {
    rogue_attack_t::execute();

    // 12 Nov 2026: the buff was built but never read, so the trait did nothing.
    p()->buffs.nights_vengeance->expire();

    trigger_cut_to_the_chase( execute_state );

    // BracketSim legacy compatibility: Deeper Daggers (conduit 245) goes up
    // BEFORE the bonus damage, which is what makes it self-affecting - the
    // Shadowlands comment says the same and it is the behaviour players saw.
    if ( p()->legacy_conduits.has( 245 ) )
      p()->buffs.legacy_deeper_daggers->trigger();

    // BracketSim legacy compatibility: Finality banks a bonus for the next
    // Eviscerate and is spent by it.
    if ( p()->legendary.finality )
    {
      if ( p()->buffs.legacy_finality_eviscerate->check() )
        p()->buffs.legacy_finality_eviscerate->expire();
      else
        p()->buffs.legacy_finality_eviscerate->trigger();
    }
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );

    if ( bonus_attack && p()->buffs.find_weakness->up() && result_is_hit( state->result ) )
    {
      bonus_attack->trigger_secondary_action( state->target, cast_state( state )->get_combo_points() );
    }
  }

  bool ready() override
  {
    if ( p()->talent.trickster.coup_de_grace->ok() && p()->buffs.escalating_blade->at_max_stacks() )
      return false;

    return rogue_attack_t::ready();
  }

  rogue_attack_t* shadow_clone_attack() const override
  { return p()->active.shadow_clone_attack.eviscerate; }
};

// Fan of Knives ============================================================

struct fan_of_knives_t: public rogue_attack_t
{
  // Legacy Azerite: Echoing Blades. A guaranteed-crit splash off the first few
  // critical Fan of Knives hits of each cast.
  struct legacy_echoing_blades_t : public rogue_attack_t
  {
    legacy_echoing_blades_t( util::string_view name, rogue_t* p ) :
      rogue_attack_t( name, p, p->find_spell( 287653 ) )
    {
      aoe = -1;
      background = true;
      may_miss = may_block = may_dodge = may_parry = false;
      base_dd_min = base_dd_max = p->azerite.echoing_blades.value( 6 );
    }

    double composite_crit_chance() const override
    { return 1.0; }
  };

  legacy_echoing_blades_t* legacy_echoing_blades;
  int legacy_echoing_blades_crit_count;

  fan_of_knives_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ):
    rogue_attack_t( name, p, p->spec.fan_of_knives, options_str ),
    legacy_echoing_blades( nullptr ), legacy_echoing_blades_crit_count( 0 )
  {
    energize_type     = action_energize::ON_HIT;
    energize_resource = RESOURCE_COMBO_POINT;
    energize_amount   = data().effectN( 2 ).base_value();

    aoe = -1;
    reduced_aoe_targets = data().effectN( 3 ).base_value();
    affected_by.mid1_assassination_4pc = true;

    if ( p->talent.deathstalker.follow_the_blood->ok() )
    {
      affected_by.follow_the_blood.direct = true;
    }

    if ( p->azerite.echoing_blades.ok() )
    {
      legacy_echoing_blades = p->get_background_action<legacy_echoing_blades_t>( "legacy_echoing_blades" );
      add_child( legacy_echoing_blades );
    }

    // BracketSim legacy compatibility: the conduit Poisoned Katar (237) is two
    // effects on Fan of Knives - damage and crit chance. Shadowlands applied it
    // with apply_affecting_conduit and no effect number, which substitutes the
    // rank value into EVERY effect of the conduit spell, so both halves take
    // the same number. Copied as it stood rather than inventing a split: the
    // conduit's own tooltip prints 7% and 5%, but the API tooltip disagrees
    // with the ConduitRank table on 56 of the 93 conduits this build already
    // measures, so it is not evidence about either half.
    if ( p->legacy_conduits.has( 237 ) )
    {
      base_dd_multiplier *= 1.0 + p->legacy_conduits.percent( 237 );
      base_crit += p->legacy_conduits.percent( 237 );
    }
  }

  // Legacy Azerite: Echoing Blades
  double bonus_da( const action_state_t* state ) const override
  {
    double b = rogue_attack_t::bonus_da( state );
    b += p()->azerite.echoing_blades.value( 2 );
    return b;
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );

    if ( legacy_echoing_blades && state->result == RESULT_CRIT &&
         ++legacy_echoing_blades_crit_count <= p()->azerite.echoing_blades.spell_ref().effectN( 4 ).base_value() )
    {
      legacy_echoing_blades->execute_on_target( state->target );
    }
  }

  double action_multiplier() const override
  {
    double m = rogue_attack_t::action_multiplier();

    if ( p()->talent.assassination.flying_daggers.ok() )
    {
      if ( target_list().size() >= p()->talent.assassination.flying_daggers->effectN( 2 ).base_value() )
      {
        m *= 1.0 + p()->talent.assassination.flying_daggers->effectN( 1 ).percent();
      }
    }

    return m;
  }

  double composite_poison_flat_modifier( const action_state_t* state ) const override
  {
    // 2025-05-01 -- Implemented in rogue_poison_t::trigger() with discovery that this functions as a distinct roll
    if( !p()->bugs && p()->talent.assassination.thrown_precision->ok() && state->result == RESULT_CRIT )
      return 1.0;

    return rogue_attack_t::composite_poison_flat_modifier( state );
  }

  void execute() override
  {
    // Legacy Azerite: Echoing Blades caps its splashes per cast.
    legacy_echoing_blades_crit_count = 0;

    rogue_attack_t::execute();

    if ( crit_any_target && p()->talent.deathstalker.momentum_of_despair->ok() )
    {
      p()->buffs.momentum_of_despair->trigger();
    }
  }

  bool procs_poison() const override
  { return true; }

  bool procs_deal_fate() const override
  { return true; }
};

// Feint ====================================================================

struct feint_t : public rogue_attack_t
{
  feint_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ):
    rogue_attack_t( name, p, p->spell.feint, options_str )
  {
  }

  void execute() override
  {
    rogue_attack_t::execute();
    p()->buffs.feint->trigger();
  }
};

// Garrote ==================================================================

struct garrote_t : public rogue_attack_t
{
  garrote_t( util::string_view name, rogue_t* p, const spell_data_t* s, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, s, options_str )
  {
  }

  double composite_persistent_multiplier( const action_state_t* s ) const override
  {
    double m = rogue_attack_t::composite_persistent_multiplier( s );

    if ( p()->talent.assassination.improved_garrote->ok() &&
         p()->stealthed( STEALTH_IMPROVED_GARROTE ) )
    {
      m *= 1.0 + p()->spec.improved_garrote_buff->effectN( 2 ).percent();
    }

    return m;
  }

  double composite_poison_flat_modifier( const action_state_t* s ) const override
  {
    // Set bonus guarantees application of poisons on cast, rather than the normal rate
    if ( p()->set_bonuses.mid1_assassination_2pc->ok() )
    {
      return 1.0;
    }

    return rogue_attack_t::composite_poison_flat_modifier( s );
  }

  timespan_t composite_dot_duration( const action_state_t* s ) const override
  {
    timespan_t duration = rogue_attack_t::composite_dot_duration( s );
    duration *= 1.0 / cast_state( s )->get_exsanguinated_rate();
    return duration;
  }

  void tick( dot_t* d ) override
  {
    rogue_attack_t::tick( d );
    trigger_venomous_wounds( d->state );
  }

  void execute() override
  {
    rogue_attack_t::execute();

    if ( p()->talent.assassination.shrouded_suffocation->ok() && !is_secondary_action() &&
         p()->stealthed( STEALTH_BASIC | STEALTH_ROGUE ) )
    {
      trigger_combo_point_gain( as<int>( p()->talent.assassination.shrouded_suffocation->effectN( 2 ).base_value() ),
                                p()->gains.shrouded_suffocation );
    }

    // BracketSim legacy compatibility: the Azerite trait of the same name is a
    // separate source with its own combo point value, so both can pay out.
    if ( p()->azerite.shrouded_suffocation.ok() && !is_secondary_action() &&
         p()->stealthed( STEALTH_BASIC | STEALTH_ROGUE ) )
    {
      trigger_combo_point_gain(
        as<int>( p()->azerite.shrouded_suffocation.spell_ref().effectN( 2 ).base_value() ),
        p()->gains.legacy_shrouded_suffocation );
    }

    trigger_deathstalkers_mark_debuff( execute_state );
  }

  void update_ready( timespan_t cd_duration = timespan_t::min() ) override
  {
    if ( p()->talent.assassination.improved_garrote->ok() &&
         p()->stealthed( STEALTH_IMPROVED_GARROTE ) )
    {
      cd_duration = timespan_t::zero();
    }

    rogue_attack_t::update_ready( cd_duration );
  }
};

// Gouge =====================================================================

struct gouge_t : public rogue_attack_t
{
  gouge_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->talent.rogue.gouge, options_str )
  {
  }

  bool target_ready( player_t* candidate_target ) override
  {
    if ( !candidate_target->is_boss() )
      return false;

    return rogue_attack_t::target_ready( candidate_target );
  }
};

// Gloomblade ===============================================================

struct gloomblade_t : public rogue_attack_t
{
  gloomblade_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->talent.subtlety.gloomblade, options_str )
  {
    affected_by.lingering_shadow.direct = true;
  }

  // Legacy Azerite: Inevitability
  double bonus_da( const action_state_t* state ) const override
  {
    double b = rogue_attack_t::bonus_da( state );
    b += p()->azerite.inevitability.value( 3 );
    return b;
  }

  void init() override
  {
    rogue_attack_t::init();

    if ( !is_secondary_action() && p()->talent.subtlety.gloomblade->ok() )
    {
      add_child( p()->active.echoing_reprimand );
      add_child( p()->active.shadow_clone_attack.weaponmaster.gloomblade );
    }
  }

  // BracketSim legacy compatibility: Perforated Veins (conduit 248).
  double composite_da_multiplier( const action_state_t* state ) const override
  {
    return rogue_attack_t::composite_da_multiplier( state ) * ( 1.0 + p()->buffs.legacy_perforated_veins->check_stack_value() );
  }

  void execute() override
  {
    rogue_attack_t::execute();
    if ( !is_secondary_action() )
      p()->buffs.legacy_perforated_veins->expire();
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );

    trigger_unseen_blade( state );
    trigger_weaponmaster( state, p()->active.shadow_clone_attack.weaponmaster.gloomblade );
    trigger_echoing_reprimand( state );

    if ( state->result == RESULT_CRIT && p()->talent.subtlety.improved_backstab->ok() )
    {
      timespan_t duration = timespan_t::from_seconds( p()->talent.subtlety.improved_backstab->effectN( 1 ).base_value() );
      trigger_find_weakness( state, duration );
    }
  }

  rogue_attack_t* shadow_clone_attack() const override
  { return p()->active.shadow_clone_attack.gloomblade; }
};

// Kick =====================================================================

struct kick_t : public rogue_attack_t
{
  kick_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) : 
    rogue_attack_t( name, p, p->spell.kick, options_str )
  {
    is_interrupt = true;
  }

  bool target_ready( player_t* candidate_target ) override
  {
    if ( candidate_target->debuffs.casting && !candidate_target->debuffs.casting->check() )
      return false;

    return rogue_attack_t::target_ready( candidate_target );
  }
};

// Killing Spree ============================================================

struct killing_spree_tick_t : public rogue_attack_t
{
  killing_spree_tick_t( util::string_view name, rogue_t* p, const spell_data_t* s ) :
    rogue_attack_t( name, p, s )
  {
  }

  double combo_point_da_multiplier( const action_state_t* state ) const override
  {
    auto rs = cast_state( state );
    int trigger_cp = rs->get_combo_points();
    int max_cp = as<int>( p()->consume_cp_max() );

    // 2026-07-15 -- As of 12.1, Supercharging Killing Spree beyond maximum CPs increases the damage
    //               by 15% per excess combo point
    if ( trigger_cp > max_cp )
    {
      return 1.0 + p()->talent.outlaw.killing_spree->effectN( 4 ).percent() * ( trigger_cp - max_cp );
    }

    return 1.0;
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );

    if ( p()->talent.trickster.devious_distractions->ok() && weapon != nullptr && weapon->slot == SLOT_MAIN_HAND )
    {
      trigger_fazed( state );
    }
  }

  bool procs_main_gauche() const override
  // 2025-07-14 -- TOCHECK: Killing Spree's offhand spell does not have an assigned weapon on PTR
  { return weapon != nullptr && weapon->slot == SLOT_MAIN_HAND; }

  // OH hits do not proc Combat Potency
  bool procs_fatal_flourish() const override
  { return false; }

  bool procs_blade_flurry() const override
  { return true; }

  bool procs_poison() const override
  { return true; }
};

struct killing_spree_t : public rogue_attack_t
{
  rogue_attack_t* attack_mh;
  rogue_attack_t* attack_oh;

  killing_spree_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->talent.outlaw.killing_spree, options_str ),
    attack_mh( nullptr ), attack_oh( nullptr )
  {
    channeled = tick_zero = true;
    interrupt_auto_attack = true;

    // Assume we can react to the ending of Killing Spree faster than the 250ms channel_lag setting
    // through the use of [nochannel] macros, or in some cases reacting to the combo point generation
    // to cancel it early with another action
    ability_lag = p->world_lag;

    attack_mh = p->get_secondary_trigger_action<killing_spree_tick_t>( 
        secondary_trigger::KILLING_SPREE, "killing_spree_mh", p->spec.killing_spree_mh_attack );
    attack_oh = p->get_secondary_trigger_action<killing_spree_tick_t>( 
        secondary_trigger::KILLING_SPREE, "killing_spree_oh", p->spec.killing_spree_oh_attack );

    add_child( attack_mh );
    add_child( attack_oh );

    snapshot_flags |= STATE_HASTE; // Core handling of this fails even though it is channeled due to no base dot_duration
  }

  void init() override
  {
    rogue_attack_t::init();

    // Manual handling of last_tick expire -- Note: Killing Spree is not affected if talented into Inevitabile End
    if ( p()->talent.rogue.cold_blooded_killer->ok() && p()->buffs.cold_blood->is_affecting( &data() ) && !cold_blood_consumed_proc )
    {
      cold_blood_consumed_proc = p()->get_proc( "Cold Blood " + name_str );
    }
  }

  timespan_t tick_time( const action_state_t* s ) const override
  { 
    timespan_t hasted_tick = data().effectN( 1 ).period() * s->haste;

    // 2026-07-15 -- As of 12.1, Adrenaline Rush reduces the tick rate by 20%
    if ( p()->buffs.adrenaline_rush->check() )
    {
      hasted_tick *= 1.0 + p()->talent.outlaw.adrenaline_rush->effectN( 8 ).percent();
    }

    return hasted_tick;
  }

  timespan_t composite_dot_duration( const action_state_t* s ) const override
  {
    auto rs = cast_state( s );
    int trigger_cp = rs->get_combo_points();
    int max_cp = as<int>( p()->consume_cp_max() );

    // 2026-07-15 -- As of 12.1, Supercharging Killing Spree beyond maximum CPs no longer affects duration
    if ( trigger_cp > max_cp )
      trigger_cp = max_cp;

    return tick_time( s ) * trigger_cp;
  }

  void execute() override
  {
    rogue_attack_t::execute();

    trigger_restless_blades( execute_state );
    trigger_hand_of_fate( execute_state );
    p()->buffs.killing_spree->trigger( composite_dot_duration( execute_state ) );

    if ( p()->talent.trickster.flawless_form->ok() )
    {
      p()->buffs.flawless_form->execute();
    }

    if ( p()->talent.trickster.disorienting_strikes->ok() )
    {
      p()->buffs.disorienting_strikes->trigger();
    }
  }

  void tick( dot_t* d ) override
  {
    rogue_attack_t::tick( d );

    auto select_tick_target = [ this ]( dot_t* d ) {
      if ( sim->active_enemies == 1 || sim->target_non_sleeping_list.size() <= 1 )
        return d->target;

      // 2026-12-12 -- Current approximation of primary target preference, starting at 75% for 2T
      //               May be approaching (1.0 + (1.0 / std::pow(num_targets, 0.75)) / 3.0 instead
      if ( rng().roll( ( 1.0 + ( 1.0 / sim->target_non_sleeping_list.size() ) ) / 3.0 ) )
        return d->target;

      return rng().range( sim->target_non_sleeping_list );
    };

    attack_mh->trigger_secondary_action( select_tick_target( d ), cast_state( execute_state )->get_combo_points() );
    attack_oh->trigger_secondary_action( select_tick_target( d ), cast_state( execute_state )->get_combo_points() );

    if ( p()->spec.killing_spree_energize->ok() && d->current_tick > 0 )
    {
      trigger_combo_point_gain( as<int>( p()->spec.killing_spree_energize->effectN( 1 ).base_value() ), p()->gains.killing_spree );
    }
  }

  void last_tick( dot_t* d ) override
  {
    rogue_attack_t::last_tick( d );

    // 2025-03-01 -- Cold Blood is now only consumed at the end of Killing Spree
    //               Note: Can still be consumed mid-Killing Spree by things like Hand of Fate
    if ( cold_blood_consumed_proc && p()->buffs.cold_blood->check() )
    {
      p()->buffs.cold_blood->expire();
      cold_blood_consumed_proc->occur();
    }
  }

  bool consumes_supercharger() const override
  { return true; }
};

// Kingsbane ================================================================

struct kingsbane_t : public rogue_attack_t
{
  struct implacable_strikes_t : public rogue_attack_t
  {
    struct implacable_strike_physical_t : public rogue_attack_t
    {
      implacable_strike_physical_t( util::string_view name, rogue_t* p, const spell_data_t* s ) :
        rogue_attack_t( name, p, s )
      {
        dual = true;
      }

      bool procs_poison() const override
      { return true; }

      bool procs_cold_blood( const action_state_t* ) const override
      { return true; }
    };

    struct implacable_strike_nature_t : public rogue_attack_t
    {
      implacable_strike_nature_t( util::string_view name, rogue_t* p, const spell_data_t* s ) :
        rogue_attack_t( name, p, s )
      {
        dual = true;
      }
    };

    implacable_strike_nature_t* nature_strike;
    implacable_strike_physical_t* physical_strike;

    implacable_strikes_t( util::string_view name, rogue_t* p ) :
      rogue_attack_t( name, p, p->spec.implacable_damage ),
      nature_strike( nullptr ), physical_strike( nullptr )
    {
      nature_strike = p->get_background_action<implacable_strike_nature_t>(
        "implacable_strikes_nature", p->spec.implacable_damage_nature );
      physical_strike = p->get_background_action<implacable_strike_physical_t>(
        "implacable_strikes_physical", p->spec.implacable_damage_physical );
    }

    void tick( dot_t* d ) override
    {
      rogue_attack_t::tick( d );
      nature_strike->execute_on_target( d->target );
      physical_strike->execute_on_target( d->target );
    }
  };

  implacable_strikes_t* implacable_strikes;

  kingsbane_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->talent.assassination.kingsbane, options_str ),
    implacable_strikes( nullptr )
  {

    if ( p->talent.assassination.implacable_3->ok() )
    {
      implacable_strikes = p->get_background_action<implacable_strikes_t>( "implacable_strikes" );
      add_child( implacable_strikes->nature_strike );
      add_child( implacable_strikes->physical_strike );
    }
  }

  double composite_da_multiplier( const action_state_t* state ) const override
  {
    double m = rogue_attack_t::composite_da_multiplier( state );

    // 2028-08-31 -- Currently appears to double-dip from both Mastery and Implacable in-game
    if ( p()->bugs )
    {
      m *= 1.0 + p()->cache.mastery_value();
      m *= 1.0 + p()->talent.assassination.implacable_2->effectN( 2 ).percent();
    }

    return m;
  }

  double composite_ta_multiplier( const action_state_t* state ) const override
  {
    double m = rogue_attack_t::composite_ta_multiplier( state );

    // 2028-08-31 -- Currently appears to double-dip from Implacable in-game
    if ( p()->bugs )
    {
      m *= 1.0 + p()->talent.assassination.implacable_2->effectN( 3 ).percent();
    }

    return m;
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );

    if ( result_is_hit( state->result ) )
    {
      if ( implacable_strikes )
      {
        implacable_strikes->execute_on_target( state->target );
      }

      trigger_supercharger();
      trigger_caustic_spatter_debuff( state ); // MIDNIGHT TOCHECK -- Timing?
      p()->buffs.symbolic_victory->trigger();
    }
  }

  void last_tick( dot_t* d ) override
  {
    rogue_attack_t::last_tick( d );
    
    // MIDNIGHT TOCHECK -- Rounding/min stacks?
    if ( p()->buffs.kingsbane->check() >= 5 )
    {
      p()->buffs.regicides_reward->trigger( p()->buffs.kingsbane->check() / 5 );
    }

    p()->buffs.kingsbane->expire();
  }
};

// Pistol Shot ==============================================================

struct pistol_shot_t : public rogue_attack_t
{
  struct void_bullet_t : public rogue_attack_t
  {
    void_bullet_t( util::string_view name, rogue_t* p ) :
      rogue_attack_t( name, p, p->spec.mid3_outlaw_2pc_attack )
    {
      energize_type = action_energize::ON_CAST;
      energize_resource = RESOURCE_COMBO_POINT;
      energize_amount = static_cast<int>( p->spec.mid3_outlaw_2pc_energize->effectN( 1 ).base_value() );

      s_data_reporting = p->spec.pistol_shot;
    }

    void execute() override
    {
      rogue_attack_t::execute();

      p()->buffs.mid3_outlaw_4pc->trigger();
    }
  };

  pistol_shot_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spec.pistol_shot, options_str )
  {
    ap_type = attack_power_type::WEAPON_BOTH;
  }

  void init() override
  {
    rogue_attack_t::init();

    if ( !is_secondary_action() )
    {
      add_child( p()->active.fan_the_hammer );
      if ( p()->active.concealed_blunderbuss )
      {
        add_child( p()->active.concealed_blunderbuss );
      }

      if ( p()->set_bonuses.mid3_outlaw_2pc->ok() )
      {
        add_child( p()->active.void_bullet );
      }
    }
  }

  double cost_pct_multiplier() const override
  {
    double c = rogue_attack_t::cost_pct_multiplier();

    if ( p()->buffs.opportunity->check() )
    {
      c *= 1.0 + p()->buffs.opportunity->data().effectN( 1 ).percent();
    }

    return c;
  }

  double action_multiplier() const override
  {
    double m = rogue_attack_t::action_multiplier();

    m *= 1.0 + p()->buffs.opportunity->value();

    if ( !is_secondary_action() )
    {
      m *= 1.0 + p()->buffs.greenskins_wickers->value();
    }

    if ( secondary_trigger_type == secondary_trigger::FAN_THE_HAMMER )
    {
      m *= 1.0 - p()->talent.outlaw.fan_the_hammer->effectN( 3 ).percent();
    }

    return m;
  }

  // BracketSim legacy compatibility: Deadshot is banked by Between the Eyes and
  // spent by the next Pistol Shot.
  double bonus_da( const action_state_t* s ) const override
  {
    double b = rogue_attack_t::bonus_da( s );

    b += p()->buffs.deadshot->stack_value();

    return b;
  }

  double generate_cp() const override
  {
    double g = rogue_attack_t::generate_cp();

    if ( p()->talent.outlaw.quick_draw->ok() && p()->buffs.opportunity->check() )
    {
      g += p()->spec.quick_draw_energize->effectN( 1 ).base_value();
    }

    return g;
  }

  void execute() override
  {
    rogue_attack_t::execute();

    // Opportunity-Triggered Mechanics
    if ( p()->buffs.opportunity->check() )
    {
      if ( p()->talent.outlaw.quick_draw->ok() )
      {
        const int cp_gain = as<int>( p()->spec.quick_draw_energize->effectN( 1 ).base_value() );
        trigger_combo_point_gain( cp_gain, p()->gains.quick_draw );
      }

      // 2026-01-05 -- According to patch notes Audacity no longer triggers from Fan the Hammer
      if ( p()->talent.outlaw.audacity->ok() && !is_secondary_action() )
      {
        p()->buffs.audacity->trigger( 1, buff_t::DEFAULT_VALUE(), p()->extra_attack_proc_chance() );
      }
    }

    p()->buffs.opportunity->decrement();

    if ( !is_secondary_action() )
    {
      timespan_t trigger_delay = 0_ms;

      // Fan the Hammer
      if ( p()->active.fan_the_hammer )
      {
        unsigned int num_shots = std::min( p()->buffs.opportunity->check(),
                                           as<int>( p()->talent.outlaw.fan_the_hammer->effectN( 1 ).base_value() ) );
        for ( unsigned i = 0; i < num_shots; ++i )
        {
          trigger_delay += 0.1_s;
          p()->active.fan_the_hammer->trigger_secondary_action( execute_state->target, trigger_delay );
        }
      }

      // Void Bullet
      if ( p()->active.void_bullet )
      {
        unsigned int num_shots = rng().roll( p()->set_bonuses.mid3_outlaw_4pc->effectN( 1 ).percent() ) ? 2 : 1;
        for ( unsigned i = 0; i < num_shots; ++i )
        {
          // Void Bullets are queued after Fan the Hammer has finished firing
          trigger_delay += 0.1_s;
          p()->active.void_bullet->trigger_secondary_action( execute_state->target, trigger_delay );
        }
      }
    }

    if ( p()->active.concealed_blunderbuss && !is_secondary_action() )
    {
      const unsigned num_shots = as<unsigned>( p()->buffs.concealed_blunderbuss->value() );
      for ( unsigned i = 0; i < num_shots; ++i )
      {
        p()->active.concealed_blunderbuss->trigger_secondary_action( execute_state->target, 0.1_s * ( 1 + i ) );
      }
      p()->buffs.concealed_blunderbuss->expire();
    }

    if ( !is_secondary_action() )
    {
      p()->buffs.greenskins_wickers->expire();
    }

    // BracketSim legacy compatibility: Deadshot is consumed by the shot it buffs.
    p()->buffs.deadshot->expire();

    if ( p()->talent.trickster.clever_combatant->ok() )
    {
      trigger_unseen_blade( execute_state );
    }
  }

  bool procs_fatal_flourish() const override
  { return true; }

  bool procs_poison() const override
  { return true; }

  bool procs_blade_flurry() const override
  { return true; }

  bool procs_seal_fate() const override
  { return false; }
};

// Main Gauche ==============================================================

struct main_gauche_t : public rogue_attack_t
{
  main_gauche_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->mastery.main_gauche_attack )
  {
  }

  double attack_direct_power_coefficient( const action_state_t* s ) const override
  {
    double ap = rogue_attack_t::attack_direct_power_coefficient( s );

    // Main Gauche is not set up like most masteries as it is a flat mod instead of a percent mod
    // Need to reference the 2nd effect and directly apply the sp_coeff instead of dividing by 100
    ap += p()->cache.mastery() * p()->mastery.main_gauche->effectN( 2 ).sp_coeff();

    return ap;
  }

  bool procs_fatal_flourish() const override
  { return true; }

  bool procs_poison() const override
  { return true; }

  bool procs_blade_flurry() const override
  { return true; }
};

// Mutilate =================================================================

struct mutilate_t : public rogue_attack_t
{
  struct mutilate_strike_t : public rogue_attack_t
  {
    mutilate_strike_t( util::string_view name, rogue_t* p, const spell_data_t* s ) :
      rogue_attack_t( name, p, s )
    {
      affected_by.mid1_assassination_4pc = true;
    }

    void impact( action_state_t* state ) override
    {
      rogue_attack_t::impact( state );
      trigger_doomblade( state );
    }

    // BracketSim legacy compatibility: Maim, Mangle. Shadowlands raised
    // Mutilate's damage by the rank value against anything carrying Garrote.
    double composite_target_multiplier( player_t* target ) const override
    {
      double m = rogue_attack_t::composite_target_multiplier( target );

      if ( p()->legacy_conduits.has( 239 ) && td( target )->dots.garrote->is_ticking() )
        m *= 1.0 + p()->legacy_conduits.percent( 239 );

      return m;
    }

    bool procs_seal_fate() const override
    { return true; }

    bool procs_deal_fate() const override
    { return true; }

    bool procs_cold_blood( const action_state_t* ) const override
    { return true; }
  };

  mutilate_strike_t* mh_strike;
  mutilate_strike_t* oh_strike;

  mutilate_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spec.mutilate, options_str ),
    mh_strike( nullptr ), oh_strike( nullptr )
  {
    if ( p->main_hand_weapon.type != WEAPON_DAGGER || p->off_hand_weapon.type != WEAPON_DAGGER )
    {
      sim->errorf( "Player %s attempting to execute Mutilate without two daggers equipped.", p->name() );
      background = true;
    }

    mh_strike = p->get_background_action<mutilate_strike_t>( "mutilate_mh", data().effectN( 3 ).trigger() );
    oh_strike = p->get_background_action<mutilate_strike_t>( "mutilate_oh", data().effectN( 4 ).trigger() );
    add_child( mh_strike );
    add_child( oh_strike );

    add_child( p->active.doomblade );
    add_child( p->active.echoing_reprimand );
  }

  void execute() override
  {
    // Legacy Azerite: Double Dose counts poison procs within a single Mutilate.
    p()->buffs.legacy_double_dose->expire();

    rogue_attack_t::execute();

    if ( result_is_hit( execute_state->result ) )
    {
      mh_strike->execute_on_target( execute_state->target );
      oh_strike->execute_on_target( execute_state->target );

      if ( p()->active.legacy_double_dose &&
           p()->buffs.legacy_double_dose->check() == p()->buffs.legacy_double_dose->max_stack() )
      {
        p()->active.legacy_double_dose->execute_on_target( execute_state->target );
      }

      trigger_blindside( execute_state );
      trigger_echoing_reprimand( execute_state );
    }
  }

  bool has_amount_result() const override
  { return true; }

  bool ready() override
  {
    // Blindside overrides Mutilate with Ambush in the action bar when the buff is present
    if ( p()->buffs.blindside->check() )
      return false;

    return rogue_attack_t::ready();
  }
};

// Roll the Bones ===========================================================

struct roll_the_bones_t : public rogue_spell_t
{
  timespan_t precombat_seconds;

  roll_the_bones_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_spell_t( name, p, p->spec.roll_the_bones ),
    precombat_seconds( 0_s )
  {
    add_option( opt_timespan( "precombat_seconds", precombat_seconds ) );
    parse_options( options_str );

    harmful = false;
    dot_duration = timespan_t::zero();
    set_target( p );
  }

  void execute() override
  {
    rogue_spell_t::execute();

    timespan_t d = p()->buffs.roll_the_bones->data().duration();
    if ( precombat_seconds > 0_s && !p()->in_combat )
      d -= precombat_seconds;

    p()->buffs.roll_the_bones->trigger( d );
  }
};

// Rupture ==================================================================

struct rupture_t : public rogue_attack_t
{
  rupture_t( util::string_view name, rogue_t* p, const spell_data_t* s, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, s, options_str )
  {
  }

  timespan_t composite_dot_duration( const action_state_t* s ) const override
  {
    const auto rs = cast_state( s );
    timespan_t duration = data().duration() * ( 1 + rs->get_combo_points() );
    duration *= 1.0 / rs->get_exsanguinated_rate();
    return duration;
  }

  double composite_persistent_multiplier( const action_state_t* s ) const override
  {
    double m = rogue_attack_t::composite_persistent_multiplier( s );
    return m;
  }

  void execute() override
  {
    rogue_attack_t::execute();

    // BracketSim legacy compatibility: Finality banks a bonus for the next
    // Rupture and is spent by it.
    if ( p()->legendary.finality )
    {
      if ( p()->buffs.legacy_finality_rupture->check() )
        p()->buffs.legacy_finality_rupture->expire();
      else
        p()->buffs.legacy_finality_rupture->trigger();
    }

    // Legacy Azerite: Replicating Shadows spreads from the last Rupture the
    // player applied by hand, so a copy must not become the new origin.
    if ( !is_secondary_action() && execute_state )
      p()->legacy_last_rupture_target = execute_state->target;

    // Legacy Azerite: Night's Vengeance arms the next Eviscerate off a hand-cast
    // Rupture, which is what Nightblade became.
    if ( p()->azerite.nights_vengeance.ok() && !background && execute_state &&
         result_is_hit( execute_state->result ) )
    {
      p()->buffs.nights_vengeance->trigger();
    }

    trigger_scent_of_blood();
    trigger_hand_of_fate( execute_state );
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );

    if ( p()->active.internal_bleeding )
    {
      p()->active.internal_bleeding->trigger_secondary_action( state->target, cast_state( state )->get_combo_points() );
    }
  }

  void tick( dot_t* d ) override
  {
    rogue_attack_t::tick( d );
    trigger_venomous_wounds( d->state );
  }

  void last_tick( dot_t* d ) override
  {
    rogue_attack_t::last_tick( d );

    // Delay to allow the demise to reset() and update get_active_dots() count
    make_event( *p()->sim, [this] { trigger_scent_of_blood(); } );
  }

  std::unique_ptr<expr_t> create_expression( util::string_view name ) override
  {
    if ( util::str_compare_ci( name, "new_duration" ) )
    {
      struct new_duration_expr_t : public expr_t
      {
        rupture_t* rupture;
        double cp_max_spend;
        double base_duration;

        new_duration_expr_t( rupture_t* a ) :
          expr_t( "new_duration" ),
          rupture( a ),
          cp_max_spend( a->p()->consume_cp_max() ),
          base_duration( a->data().duration().total_seconds() )
        {
        }

        double evaluate() override
        {
          double duration = base_duration * ( 1.0 + std::min( cp_max_spend, rupture->p()->current_cp() ) );
          return std::min( duration * 1.3, duration + rupture->td( rupture->target )->dots.rupture->remains().total_seconds() );
        }
      };

      return std::make_unique<new_duration_expr_t>( this );
    }

    return rogue_attack_t::create_expression( name );
  }
};

// Legacy Azerite: Replicating Shadows ======================================
// Splash damage on a finisher, plus a copy of Rupture onto the nearest target
// that does not have one. In Battle for Azeroth the dot it copied was
// Nightblade; Subtlety's bleed is Rupture again in Midnight, so that is what is
// spread here.

struct legacy_replicating_shadows_t : public rogue_attack_t
{
  legacy_replicating_shadows_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->find_spell( 286131 ) )
  {
    background = true;
    may_miss = may_block = may_dodge = may_parry = false;
    base_dd_min = base_dd_max = p->azerite.replicating_shadows.value();
  }

  void execute() override
  {
    rogue_attack_t::execute();

    player_t* origin = p()->legacy_last_rupture_target;
    if ( !origin )
      return;

    rogue_td_t* origin_td = p()->get_target_data( origin );
    if ( !origin_td->dots.rupture->is_ticking() )
      return;

    // Nearest enemy to the origin that has no Rupture on it. Spread radius was
    // estimated at 10 yards in Battle for Azeroth.
    double min_dist = 0.0;
    player_t* spread_to = nullptr;
    for ( const auto enemy : sim->target_non_sleeping_list )
    {
      if ( p()->get_target_data( enemy )->dots.rupture->is_ticking() )
        continue;

      double dist = enemy->get_position_distance( origin->x_position, origin->y_position );
      if ( !spread_to || dist < min_dist )
      {
        min_dist = dist;
        spread_to = enemy;
      }
    }

    if ( !spread_to || min_dist >= 10.0 )
      return;

    auto copy = p()->find_secondary_trigger_action<rupture_t>(
        secondary_trigger::LEGACY_REPLICATING_SHADOWS, "legacy_replicating_shadows_rupture" );
    if ( copy )
      copy->trigger_secondary_action( spread_to, cast_state( origin_td->dots.rupture->state )->get_combo_points() );
  }
};

// Legacy Azerite: Nothing Personal =========================================

struct legacy_nothing_personal_t : public rogue_attack_t
{
  legacy_nothing_personal_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->find_spell( 286581 ) )
  {
    background = true;
    may_dodge = may_parry = may_block = may_crit = false;
    tick_may_crit = hasted_ticks = true;
    base_td = p->azerite.nothing_personal.value();
  }
};

// BracketSim legacy compatibility: Akaari's Soul Fragment ==================
// "After using Shadowstrike or Cheap Shot, your target suffers a Shadowstrike from the shadows 2 sec later, at 25%
// effectiveness." Shadowlands SimC drove it from the 2 s debuff 341111's tick; one delayed echo per cast is the text.
struct legacy_akaaris_shadowstrike_t : public rogue_attack_t
{
  legacy_akaaris_shadowstrike_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->find_spell( 345121 ) )
  {
    background = true;
    double pct = p->find_spell( 340090 )->effectN( 2 ).percent();
    base_multiplier *= pct > 0 ? pct : 0.25;
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );
    // 9.2: the echo builds Perforated Veins like any Shadowstrike.
    if ( p()->legacy_conduits.has( 248 ) && result_is_hit( state->result ) )
      p()->buffs.legacy_perforated_veins->trigger();
  }
};

static void legacy_trigger_akaari( rogue_t* p, const action_state_t* state )
{
  if ( !p->active.legacy_akaaris_shadowstrike || !state->action->result_is_hit( state->result ) )
    return;
  player_t* target = state->target;
  timespan_t delay = p->find_spell( 341111 )->duration();
  if ( delay <= 0_ms )
    delay = 2_s;
  // 25 Nov 2026 audit #51: 341111 is one debuff that refreshes, so strikes inside its 2 s merge into one echo, 2 s
  // after the last (9.2.7 sc_rogue.cpp:6767-6775). Only the latest scheduled echo fires.
  rogue_td_t* tdata = p->get_target_data( target );
  const unsigned gen = ++tdata->legacy_akaari_gen;
  make_event( *p->sim, delay, [ p, target, tdata, gen ] {
    if ( tdata->legacy_akaari_gen == gen && !target->is_sleeping() )
      p->active.legacy_akaaris_shadowstrike->execute_on_target( target );
  } );
}

// Legacy Azerite: Double Dose ==============================================

struct legacy_double_dose_t : public rogue_attack_t
{
  legacy_double_dose_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->find_spell( 273009 ) )
  {
    background = true;
    may_miss = may_block = may_dodge = may_parry = false;
    base_dd_min = base_dd_max = p->azerite.double_dose.value();
  }
};

// Scoundrel Strike =========================================================

struct scoundrel_strike_t : public rogue_attack_t
{
  scoundrel_strike_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spec.scoundrel_strike_attack )
  {
  }

  bool procs_poison() const override
  { return true; }

  bool procs_blade_flurry() const override
  { return true; }
};

// Secret Technique =========================================================

struct secret_technique_t : public rogue_attack_t
{
  struct secret_technique_shadow_clone_t : public shadow_clone_t
  {
    secret_technique_shadow_clone_t( util::string_view name, rogue_t* p, const spell_data_t* s ) :
      shadow_clone_t( name, p, s )
    {
      aoe = -1;
      full_amount_targets = 1; // 2025-05-30 -- Primary target is not reduced by sqrt scaling
      reduced_aoe_targets = p->spec.secret_technique->effectN( 6 ).base_value() - 1;
    }

    double composite_da_multiplier( const action_state_t* state ) const override
    {
      double m = shadow_clone_t::composite_da_multiplier( state );

      if ( p()->buffs.mid3_subtlety_2pc->check() )
      {
        m *= p()->spec.mid3_subtlety_2pc_buff->effectN( 1 ).percent(); // Scripted value
      }

      return m;
    }

    // 02-12-2026 -- The shadow clone attack mirrors the primary vs. AoE damage scaling
    // 08-02-2926 -- This no longer appears to be the case and it is full damage
    double composite_target_multiplier( player_t* target ) const override
    {
      double m = shadow_clone_t::composite_target_multiplier( target );

      if ( !p()->bugs && target != this->target )
        m *= p()->spec.secret_technique->effectN( 3 ).percent();

      return m;
    }
  };

  struct secret_technique_attack_t : public rogue_attack_t
  {
    secret_technique_attack_t( util::string_view name, rogue_t* p, const spell_data_t* s ) :
      rogue_attack_t( name, p, s )
    {
      aoe = -1;
      full_amount_targets = 1; // 2025-05-30 -- Primary target is not reduced by sqrt scaling
      affected_by.mid1_subtlety_2pc = true;
    }

    void init() override
    {
      rogue_attack_t::init();

      // 2026-08-02 -- Currently only the physical player attack has reduced AoE scaling
      if ( secondary_trigger_type == secondary_trigger::SECRET_TECHNIQUE )
      {
        reduced_aoe_targets = p()->spec.secret_technique->effectN( 6 ).base_value() - 1;
      }
    }

    double composite_da_multiplier( const action_state_t* state ) const override
    {
      double m = rogue_attack_t::composite_da_multiplier( state );

      if ( secondary_trigger_type == secondary_trigger::SECRET_TECHNIQUE_CLONE )
      {
        // Secret Technique clones count as pets and benefit from pet modifiers
        m *= p()->cache.pet_damage_multiplier( state, true );
      }

      if ( p()->buffs.mid3_subtlety_2pc->check() )
      {
        m *= p()->spec.mid3_subtlety_2pc_buff->effectN( 1 ).percent(); // Scripted value
      }

      return m;
    }

    double combo_point_da_multiplier( const action_state_t* state ) const override
    {
      return static_cast<double>( cast_state( state )->get_combo_points() );
    }

    double composite_target_multiplier( player_t* target ) const override
    {
      double m = rogue_attack_t::composite_target_multiplier( target );

      if ( target != this->target )
        m *= p()->spec.secret_technique->effectN( 3 ).percent();

      return m;
    }

    void execute() override
    {
      rogue_attack_t::execute();

      if ( hit_any_target && secondary_trigger_type == secondary_trigger::SECRET_TECHNIQUE_CLONE &&
           p()->talent.subtlety.ancient_arts_2->ok() && rng().roll( p()->talent.subtlety.ancient_arts_2->effectN( 1 ).percent() ) )
      {
        trigger_shadow_techniques_buff( execute_state );
      }
    }

    void impact( action_state_t* state ) override
    {
      rogue_attack_t::impact( state );

      if ( p()->talent.trickster.devious_distractions->ok() )
      {
        trigger_fazed( state );
      }
    }

    // 2023-10-02 -- Clone attacks do not trigger Shadow Blades proc damage
    // 2025-02-08 -- Fixed on 11.1 PTR
    bool procs_shadow_blades_damage() const override
    { return true; }
  };

  secret_technique_attack_t* player_attack;
  secret_technique_attack_t* clone_attack;
  secret_technique_attack_t* mid3_subtlety_4pc_attack;

  timespan_t clone_delay_1;
  timespan_t clone_delay_2;
  timespan_t clone_delay_apex;
  timespan_t clone_delay_mid3_subtlety_4pc;

  secret_technique_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spec.secret_technique, options_str ),
    mid3_subtlety_4pc_attack( nullptr )
  {
    may_miss = false;

    player_attack = p->get_secondary_trigger_action<secret_technique_attack_t>(
      secondary_trigger::SECRET_TECHNIQUE, "secret_technique_player", p->spec.secret_technique_attack );
    player_attack->update_flags &= ~STATE_CRIT; // Hotfixed to snapshot in Cold Blood on delayed attacks
    clone_attack = p->get_secondary_trigger_action<secret_technique_attack_t>(
      secondary_trigger::SECRET_TECHNIQUE_CLONE, "secret_technique_clones", p->spec.secret_technique_clone_attack );
    clone_attack->update_flags &= ~STATE_CRIT; // Hotfixed to snapshot in Cold Blood on delayed clone attacks

    add_child( player_attack );
    add_child( clone_attack );

    clone_delay_1 = timespan_t::from_seconds( p->spec.secret_technique_clone_trigger_1->missile_speed() );
    clone_delay_2 = timespan_t::from_seconds( p->spec.secret_technique_clone_trigger_2->missile_speed() );
    clone_delay_apex = timespan_t::from_seconds( p->spec.secret_technique_clone_trigger_ancient_arts->missile_speed() );

    if ( p->set_bonuses.mid3_subtlety_4pc->ok() )
    {
      // 2026-12-14 -- PTR TOCHECK -- Double check apex delay and Cold Blood snapshot
      mid3_subtlety_4pc_attack = p->get_secondary_trigger_action<secret_technique_attack_t>(
        secondary_trigger::SECRET_TECHNIQUE_CLONE, "secret_technique_mid3_4pc", p->spec.mid3_subtlety_4pc_attack );
      mid3_subtlety_4pc_attack->update_flags &= ~STATE_CRIT; // Hotfixed to snapshot in Cold Blood on delayed clone attacks
      add_child( mid3_subtlety_4pc_attack );
      clone_delay_mid3_subtlety_4pc = timespan_t::from_seconds( p->spec.mid3_subtlety_4pc_clone_trigger->missile_speed() );
    }
  }

  void execute() override
  {
    rogue_attack_t::execute();

    int cp = cast_state( execute_state )->get_combo_points();

    // All attacks need to snapshot the state here due to the delayed attacks snapshotting Cold Blood
    // Hit of the main char happens right after the primary cast.
    auto player_state = player_attack->get_state();
    player_state->target = execute_state->target;
    player_attack->cast_state( player_state )->set_combo_points( cp, cp );
    player_attack->snapshot_internal( player_state, player_attack->snapshot_flags, player_attack->amount_type( player_state ) );
    player_attack->trigger_secondary_action( player_state );

    // The clones seem to hit 1s and 1.3s later (no time reference in spell data though)
    // Trigger tracking buff for APL conditions until final clone's damage
    auto clone_state = clone_attack->get_state();
    clone_state->target = execute_state->target;
    clone_attack->cast_state( clone_state )->set_combo_points( cp, cp );
    clone_attack->snapshot_internal( clone_state, clone_attack->snapshot_flags, clone_attack->amount_type( clone_state ) );
    auto clone_state_2 = clone_attack->get_state( clone_state );

    // 2026-08-02 -- When Apex clones are triggered, Secret Technique clones are set to the same delay
    const timespan_t base_delay = 400_ms + ( p()->buffs.ancient_arts->check() * clone_delay_apex );
    clone_attack->trigger_secondary_action( clone_state, p()->buffs.ancient_arts->check() ? base_delay : base_delay + clone_delay_1);
    clone_attack->trigger_secondary_action( clone_state_2, p()->buffs.ancient_arts->check() ? base_delay : base_delay + clone_delay_2 );
    p()->buffs.secret_technique->trigger( p()->buffs.ancient_arts->check() ? base_delay : base_delay + clone_delay_2 );

    // 2026-12-14 -- PTR TOCHECK - Assumed for now to function the same as the other two shadow clone attacks
    if ( mid3_subtlety_4pc_attack )
    {
      auto clone_state_4pc = mid3_subtlety_4pc_attack->get_state();
      clone_state_4pc->target = execute_state->target;
      mid3_subtlety_4pc_attack->cast_state( clone_state_4pc )->set_combo_points( cp, cp );
      mid3_subtlety_4pc_attack->snapshot_internal( clone_state_4pc, mid3_subtlety_4pc_attack->snapshot_flags,
                                                   mid3_subtlety_4pc_attack->amount_type( clone_state_4pc ) );
      mid3_subtlety_4pc_attack->trigger_secondary_action( clone_state_4pc, p()->buffs.ancient_arts->check() ?
                                                          base_delay : base_delay + clone_delay_mid3_subtlety_4pc );
    }

    // Manually expire Cold Blood due to special handling above
    if ( p()->buffs.cold_blood->check() )
    {
      p()->buffs.cold_blood->expire();
      cold_blood_consumed_proc->occur();
    }

    if ( p()->talent.trickster.flawless_form->ok() )
    {
      p()->buffs.flawless_form->execute();
    }

    if ( p()->talent.trickster.disorienting_strikes->ok() )
    {
      p()->buffs.disorienting_strikes->trigger();
    }

    if ( p()->set_bonuses.mid3_subtlety_2pc->ok() )
    {
      // Delay both expire and application for Apex clone attack snapshot
      if ( !p()->buffs.mid3_subtlety_2pc->up() )
      {
        make_event( *p()->sim, 1_ms, [ this ] {
          p()->buffs.mid3_subtlety_2pc->trigger();
        } );
      }
      else
      {
        p()->buffs.mid3_subtlety_2pc->expire( 1_ms );
      }
    }
  }

  void update_ready( timespan_t cd_duration ) override
  {
    // This buff is done via giving a bonus charge that expires + ignoring the charge cooldown
    if ( p()->buffs.mid3_subtlety_2pc->up() )
    {
      cd_duration = timespan_t::zero();
    }
    
    rogue_attack_t::update_ready( cd_duration );
  }

  bool consumes_supercharger() const override
  { return true; }

  bool has_amount_result() const override
  { return true; }

  rogue_attack_t* shadow_clone_attack() const override
  { return p()->active.shadow_clone_attack.secret_technique; }
};

// Shadow Blades ============================================================

struct shadow_blades_attack_t : public rogue_attack_t
{
  shadow_blades_attack_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spec.shadow_blades_attack )
  {
    base_dd_min = base_dd_max = 1; // Override from 0 for snapshot_flags
    attack_power_mod.direct = 0; // Base 0.1 mod overwritten by proc damage
    affected_by.residual_shadow_multiplier = true;
  }

  bool procs_shadow_blades_damage() const override
  { return false; }
};

struct shadow_blades_t : public rogue_spell_t
{
  timespan_t precombat_seconds;

  shadow_blades_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_spell_t( name, p, p->talent.subtlety.shadow_blades ),
    precombat_seconds( 0_s )
  {
    add_option( opt_timespan( "precombat_seconds", precombat_seconds ) );
    parse_options( options_str );

    harmful = false;
    school = SCHOOL_SHADOW;
    set_target( p );

    add_child( p->active.shadow_blades_attack );
  }

  void execute() override
  {
    rogue_spell_t::execute();

    // 2022-02-07 -- Updated to extend existing buffs on hard-casts in 9.2
    p()->buffs.shadow_blades->extend_duration_or_trigger();

    if ( precombat_seconds > 0_s && !p()->in_combat )
    {
      p()->cooldowns.shadow_blades->adjust( -precombat_seconds, false );
      p()->buffs.shadow_blades->extend_duration( -precombat_seconds );
    }

    p()->buffs.cloud_cover->trigger();
  }
};

// Shadow Dance =============================================================

struct shadow_dance_t : public rogue_spell_t
{
  shadow_dance_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_spell_t( name, p, p->spec.shadow_dance, options_str )
  {
    harmful = false;
    dot_duration = timespan_t::zero(); // No need to have a tick here
    set_target( p );
  }

  void execute() override
  {
    rogue_spell_t::execute();
    p()->buffs.shadow_dance->trigger();

    // Legacy Azerite: The First Dance
    if ( p()->azerite.the_first_dance.ok() )
    {
      p()->buffs.legacy_the_first_dance->trigger();
      trigger_combo_point_gain(
          as<int>( p()->buffs.legacy_the_first_dance->data().effectN( 3 ).resource( RESOURCE_COMBO_POINT ) ),
          p()->gains.legacy_the_first_dance );
    }

    p()->buffs.symbolic_victory->trigger();
    p()->buffs.the_rotten->trigger();
    trigger_master_of_shadows();
    trigger_supercharger();

    // Stance availability is not immediate after casting Shadow Dance
    // This check is enforced in rogue_t::stealthed
    p()->waiting_for_stance_delay_ready_event = true;
    timespan_t delay = rng().gauss( p()->world_lag );
    make_event( *p()->sim, delay, [ this, delay ] {
      p()->sim->print_log( "{} triggering ready from {} stance delay of {}", *p(), *this, delay );
      p()->waiting_for_stance_delay_ready_event = false;
      p()->trigger_ready();
    } );
  }

  bool ready() override
  {
    // Cannot dance during basic stealth and cannot refresh. Vanish works.
    if ( p()->buffs.stealth->check() || p()->buffs.shadow_dance->check() )
      return false;

    return rogue_spell_t::ready();
  }
};

// Shadowstep ===============================================================

struct shadowstep_t : public rogue_spell_t
{
  shadowstep_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_spell_t( name, p, p->spell.shadowstep, options_str )
  {
    harmful = false;
    dot_duration = timespan_t::zero();
    base_teleport_distance = data().max_range();
    movement_directionality = movement_direction_type::OMNI;
  }

  void execute() override
  {
    rogue_spell_t::execute();
    p()->buffs.shadowstep->trigger();
  }

  void update_ready( timespan_t cd_duration ) override
  {
    if ( p()->talent.assassination.intent_to_kill->ok() )
    {
      if ( td( target )->dots.garrote->is_ticking() )
      {
        if ( cd_duration < 0_ms )
        {
          cd_duration = cooldown->duration;
        }
          
        cd_duration *= ( 1.0 - p()->talent.assassination.intent_to_kill->effectN( 1 ).percent() );
      }
    }

    rogue_spell_t::update_ready( cd_duration );
  }
};

// Shadowstrike =============================================================

struct shadowstrike_t : public rogue_attack_t
{
  shadowstrike_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spec.shadowstrike, options_str )
  {
  }

  // Legacy Azerite: Inevitability
  double bonus_da( const action_state_t* state ) const override
  {
    double b = rogue_attack_t::bonus_da( state );
    b += p()->azerite.inevitability.value( 3 );
    // Legacy Azerite: Blade In The Shadows - each stack adds the trait's flat
    // damage to Shadowstrike (audit 3 C10, 11 Nov 2026: it was triggered from
    // Shuriken Storm and nothing read it).
    b += p()->buffs.blade_in_the_shadows->stack_value();
    return b;
  }

  void execute() override
  {
    rogue_attack_t::execute();

    // Legacy Azerite: Blade In The Shadows stacks on Shadowstrike, after its hit.
    if ( !is_secondary_action() )
      p()->buffs.blade_in_the_shadows->trigger();
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );

    trigger_unseen_blade( state );
    trigger_weaponmaster( state, p()->active.shadow_clone_attack.weaponmaster.shadowstrike );
    trigger_find_weakness( state );
    trigger_deathstalkers_mark_debuff( state );

    // BracketSim legacy compatibility: Perforated Veins (conduit 248), Akaari's Soul Fragment (7124).
    if ( !is_secondary_action() )
    {
      if ( p()->legacy_conduits.has( 248 ) && result_is_hit( state->result ) )
        p()->buffs.legacy_perforated_veins->trigger();
      legacy_trigger_akaari( p(), state );
    }
  }

  void init() override
  {
    rogue_attack_t::init();

    if ( !is_secondary_action() )
    {
      add_child( p()->active.shadow_clone_attack.weaponmaster.shadowstrike );
    }
  }

  double action_multiplier() const override
  {
    double m = rogue_attack_t::action_multiplier();

    if ( p()->stealthed( STEALTH_BASIC ) )
    {
      m *= 1.0 + p()->spec.shadowstrike_stealth_buff->effectN( 2 ).percent();
    }

    return m;
  }

  // TODO: Distance movement support with distance targeting, next to the target
  double composite_teleport_distance( const action_state_t* ) const override
  {
    if ( is_secondary_action() )
    {
      return 0;
    }

    if ( p()->stealthed( STEALTH_BASIC ) )
    {
      return range + p()->spec.shadowstrike_stealth_buff->effectN( 1 ).base_value();
    }

    return 0;
  }

  rogue_attack_t* shadow_clone_attack() const override
  { return p()->active.shadow_clone_attack.shadowstrike; }
};

// Black Powder =============================================================

struct black_powder_t: public rogue_attack_t
{
  struct black_powder_shadow_clone_t : public shadow_clone_t
  {
    black_powder_shadow_clone_t( util::string_view name, rogue_t* p, const spell_data_t* s ) :
      shadow_clone_t( name, p, s )
    {
      aoe = -1;
      reduced_aoe_targets = p->spec.shadow_clone_black_powder_attack->effectN( 4 ).base_value();
      affected_by.lingering_shadow.direct = p->set_bonuses.mid2_subtlety_4pc->ok();
      affected_by.lingering_shadow.direct_percent = p->set_bonuses.mid2_subtlety_4pc->effectN( 1 ).percent();
    }

    double combo_point_da_multiplier( const action_state_t* state ) const override
    {
      double m = cast_state( state )->get_combo_points();

      if ( p()->talent.subtlety.potent_powder->ok() && m >= p()->talent.subtlety.potent_powder->effectN( 2 ).base_value() )
      {
        m *= 1.0 + ( p()->cache.mastery_value() * p()->talent.subtlety.potent_powder->effectN( 1 ).percent() );
      }

      return m;
    }
  };

  struct black_powder_bonus_t : public rogue_attack_t
  {
    black_powder_bonus_t( util::string_view name, rogue_t* p ) :
      rogue_attack_t( name, p, p->spec.black_powder_shadow_attack )
    {
      aoe = -1;
      reduced_aoe_targets = p->spec.black_powder->effectN( 4 ).base_value();
      affected_by.lingering_shadow.direct = p->set_bonuses.mid2_subtlety_4pc->ok();
      affected_by.lingering_shadow.direct_percent = p->set_bonuses.mid2_subtlety_4pc->effectN( 1 ).percent();
      affected_by.mid1_subtlety_2pc = true;

      if ( p->talent.subtlety.shadowed_finishers->ok() )
      {
        // Spell has the full damage coefficient and is modified via talent scripting
        base_multiplier *= p->talent.subtlety.shadowed_finishers->effectN( 1 ).percent();
      }

      if ( p->talent.deathstalker.follow_the_blood->ok() )
      {
        affected_by.follow_the_blood.direct = !p->bugs; // 2024-08-12 -- Currently does not work
      }
    }

    double combo_point_da_multiplier( const action_state_t* state ) const override
    {
      double m = static_cast<double>( cast_state( state )->get_combo_points() );

      if ( p()->talent.subtlety.potent_powder->ok() && m >= p()->talent.subtlety.potent_powder->effectN( 2 ).base_value() )
      {
        m *= 1.0 + ( p()->cache.mastery_value() * p()->talent.subtlety.potent_powder->effectN( 1 ).percent() );
      }

      return m;
    }
  };

  black_powder_bonus_t* bonus_attack;

  black_powder_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ):
    rogue_attack_t( name, p, p->spec.black_powder, options_str ),
    bonus_attack( nullptr )
  {
    aoe = -1;
    reduced_aoe_targets = p->spec.black_powder->effectN( 4 ).base_value();
    affected_by.lingering_shadow.direct = p->set_bonuses.mid2_subtlety_4pc->ok();
    affected_by.lingering_shadow.direct_percent = p->set_bonuses.mid2_subtlety_4pc->effectN( 1 ).percent();

    if ( p->talent.subtlety.shadowed_finishers->ok() )
    {
      bonus_attack = p->get_secondary_trigger_action<black_powder_bonus_t>(
        secondary_trigger::SHADOWED_FINISHERS, "black_powder_bonus" );
      add_child( bonus_attack );
    }

    if ( p->talent.deathstalker.follow_the_blood->ok() )
    {
      affected_by.follow_the_blood.direct = true;
    }
  }

  double combo_point_da_multiplier( const action_state_t* state ) const override
  {
    double m = cast_state( state )->get_combo_points();

    if ( p()->talent.subtlety.potent_powder->ok() && m >= p()->talent.subtlety.potent_powder->effectN( 2 ).base_value() )
    {
      m *= 1.0 + ( p()->cache.mastery_value() * p()->talent.subtlety.potent_powder->effectN( 1 ).percent() );
    }

    return m;
  }

  void execute() override
  {
    rogue_attack_t::execute();

    if ( bonus_attack && p()->buffs.find_weakness->up() )
    {
      bonus_attack->trigger_secondary_action( execute_state->target, cast_state( execute_state )->get_combo_points() );
    }

    // BracketSim legacy compatibility: Deeper Daggers (conduit 245), same
    // ordering as Eviscerate above.
    if ( p()->legacy_conduits.has( 245 ) )
      p()->buffs.legacy_deeper_daggers->trigger();

    // BracketSim legacy compatibility: Finality banks a bonus for the next
    // Black Powder and is spent by it.
    if ( p()->legendary.finality )
    {
      if ( p()->buffs.legacy_finality_black_powder->check() )
        p()->buffs.legacy_finality_black_powder->expire();
      else
        p()->buffs.legacy_finality_black_powder->trigger();
    }
  }

  bool procs_poison() const override
  { return true; }

  rogue_attack_t* shadow_clone_attack() const override
  { return p()->active.shadow_clone_attack.black_powder; }
};

// Shuriken Storm ===========================================================

struct shuriken_storm_t: public rogue_attack_t
{
  struct shuriken_storm_shadow_clone_t : public shadow_clone_t
  {
    shuriken_storm_shadow_clone_t( util::string_view name, rogue_t* p, const spell_data_t* s, bool trigger_ancient_arts = true ) :
      shadow_clone_t( name, p, s, trigger_ancient_arts )
    {
      aoe = -1;
      reduced_aoe_targets = data().effectN( 4 ).base_value();
      affected_by.lingering_shadow.direct = true;
    }

    double action_multiplier() const override
    {
      double m = rogue_attack_t::action_multiplier();

      if ( p()->stealthed( STEALTH_STANCE ) )
      {
        m *= 1.0 + p()->spec.shuriken_storm_rank_2->effectN( 1 ).percent();
      }

      return m;
    }
  };

  shuriken_storm_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ):
    rogue_attack_t( name, p, p->spec.shuriken_storm, options_str )
  {
    energize_type = action_energize::PER_HIT;
    energize_resource = RESOURCE_COMBO_POINT;
    energize_amount = 1;
    ap_type = attack_power_type::WEAPON_BOTH;
    // 2021-04-22- Not in the whitelist but confirmed as working in-game
    affected_by.shadow_blades_cp = true;
    affected_by.lingering_shadow.direct = true;

    aoe = -1;
    reduced_aoe_targets = data().effectN( 4 ).base_value();

    if ( p->talent.deathstalker.follow_the_blood->ok() )
    {
      affected_by.follow_the_blood.direct = true;
    }
  }

  void init() override
  {
    rogue_attack_t::init();

    if ( !is_secondary_action() )
    {
      add_child( p()->active.shadow_clone_attack.shuriken_tornado );
    }
  }

  double action_multiplier() const override
  {
    double m = rogue_attack_t::action_multiplier();

    if ( p()->stealthed( STEALTH_STANCE ) )
    {
      m *= 1.0 + p()->spec.shuriken_storm_rank_2->effectN( 1 ).percent();
    }

    return m;
  }

  void execute() override
  {
    rogue_attack_t::execute();

    if ( p()->talent.subtlety.shuriken_tornado->ok() )
    {
      trigger_shadow_clone( execute_state, p()->active.shadow_clone_attack.shuriken_tornado,
                            p()->talent.subtlety.shuriken_tornado->effectN( 1 ).percent(), 200_ms );
    }
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );

    if ( state->result == RESULT_CRIT && p()->talent.subtlety.improved_shuriken_storm->ok() )
    {
      timespan_t duration = timespan_t::from_seconds( p()->talent.subtlety.improved_shuriken_storm->effectN( 1 ).base_value() );
      trigger_find_weakness( state, duration );
    }

    if ( state->result == RESULT_CRIT && p()->talent.deathstalker.momentum_of_despair->ok() )
    {
      p()->buffs.momentum_of_despair->trigger();
    }

    if ( p()->talent.trickster.clever_combatant->ok() )
    {
      trigger_unseen_blade( state );
    }
  }

  bool procs_poison() const override
  { return true; }

  rogue_attack_t* shadow_clone_attack() const override
  { return p()->active.shadow_clone_attack.shuriken_storm; }
};

// Shuriken Toss ============================================================

struct shuriken_toss_t : public rogue_attack_t
{
  shuriken_toss_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spec.shuriken_toss, options_str )
  {
    ap_type = attack_power_type::WEAPON_BOTH;
  }

  bool procs_seal_fate() const override
  { return false; }

  rogue_attack_t* shadow_clone_attack() const override
  { return p()->active.shadow_clone_attack.shuriken_toss; }
};

// Sinister Strike ==========================================================

struct sinister_strike_t : public rogue_attack_t
{
  // BracketSim legacy (25 Nov 2026 audit #47): Triple Threat's off-hand strike (341541), which then fires the main-hand
  // extra attack (9.2.7 triple_threat_t).
  struct legacy_triple_threat_oh_t : public rogue_attack_t
  {
    rogue_attack_t* mh = nullptr;

    legacy_triple_threat_oh_t( util::string_view name, rogue_t* p ) : rogue_attack_t( name, p, p->find_spell( 341541 ) )
    {
    }

    void execute() override
    {
      rogue_attack_t::execute();
      if ( mh )
        mh->trigger_secondary_action( execute_state->target );
    }

    bool procs_main_gauche() const override
    { return true; }

    bool procs_blade_flurry() const override
    { return true; }
  };

  struct sinister_strike_extra_attack_t : public rogue_attack_t
  {
    // BracketSim legacy compatibility: the conduit Triple Threat (241). The
    // conduit's own strike is a SECOND instance of this action with this flag
    // set, so it can never roll for another one. Shadowlands used a separate
    // action for the same reason and noted that Triple Threat does not appear
    // to chain-proc; sharing one object and a member flag would be unsafe once
    // the follow-up is scheduled 300ms later.
    bool legacy_is_triple_threat = false;
    sinister_strike_extra_attack_t* legacy_triple_threat = nullptr;
    rogue_attack_t* legacy_triple_threat_oh = nullptr;  // 25 Nov 2026 audit #47

    sinister_strike_extra_attack_t( util::string_view name, rogue_t* p ) :
      rogue_attack_t( name, p, p->spec.sinister_strike_extra_attack )
    {
      energize_type = action_energize::ON_HIT;
      energize_resource = RESOURCE_COMBO_POINT;
    }

    void init() override
    {
      rogue_attack_t::init();

    // BracketSim: WEIGHTED BLADES (110211), the +45% Sinister Strike carried by the
      // EPIC stages of the rogue legendary chain - Fear/Vengeance and The
      // Sleeper/The Dreamer. The set is detected in player_t::init_special_effects()
      // and the 45% is stated there with its source, because 110211 is hollow in
      // this client.
      //
      // APPLIED IN init(), NOT IN THE CONSTRUCTOR. sim_t sequences
      // create_actions() BEFORE INIT_ACTOR_INIT_EFFECTS, so the flag is still
      // false while this action is being built; init() runs in
      // INIT_ACTOR_INIT_ACTIONS, after the set has been detected. Reading it in
      // the constructor silently did nothing and the epics tied the legendaries
      // to within 0.5%, which is how this was caught.
      if ( p()->weighted_blades_active )
        base_multiplier *= 1.45;
    }

    void execute() override
    {
      rogue_attack_t::execute();

      p()->buffs.snake_eyes->decrement();

      // 25 Nov 2026 audit #47: the roll fires an off-hand strike (341541) 300 ms later, which fires a main-hand
      // extra attack that gives no combo point (9.2.7 sc_rogue.cpp:4179-4226).
      if ( !legacy_is_triple_threat && legacy_triple_threat_oh &&
           secondary_trigger_type == secondary_trigger::SINISTER_STRIKE &&
           p()->rng().roll( p()->legacy_conduits.percent( 241 ) ) )
      {
        legacy_triple_threat_oh->trigger_secondary_action( execute_state->target, 300_ms );
      }
    }

    // Legacy Azerite: Snake Eyes - the extra Sinister Strike gets the bonus and uses a charge, as in Battle for Azeroth.
    // Keep Your Wits About You - "Additional strikes of Sinister Strike deal $s2 more damage" (12 Nov 2026: this sat
    // on the Blade Flurry cleave instead, which never happens against one target).
    double bonus_da( const action_state_t* s ) const override
    {
      return rogue_attack_t::bonus_da( s ) + p()->buffs.snake_eyes->check_value() +
             p()->azerite.keep_your_wits_about_you.value( 2 );
    }

    double composite_energize_amount( const action_state_t* ) const override
    {
      // CP generation is not in the spell data and the extra SS procs seem script-driven
      // Triple Threat's main-hand strike gives none (9.2.7).
      return ( secondary_trigger_type == secondary_trigger::SINISTER_STRIKE && !legacy_is_triple_threat ) ? 1 : 0;
    }

    void impact( action_state_t* state ) override
    {
      rogue_attack_t::impact( state );
      trigger_legacy_guile_charm( state );
    }

    bool procs_main_gauche() const override
    { return true; }

    bool procs_blade_flurry() const override
    { return true; }
  };

  sinister_strike_extra_attack_t* extra_attack;

  sinister_strike_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spec.sinister_strike, options_str )
  {
    extra_attack = p->get_secondary_trigger_action<sinister_strike_extra_attack_t>(
      secondary_trigger::SINISTER_STRIKE, "sinister_strike_extra_attack" );

    // BracketSim legacy compatibility: the conduit Triple Threat (241).
    if ( p->legacy_conduits.has( 241 ) )
    {
      auto tt = p->get_secondary_trigger_action<sinister_strike_extra_attack_t>(
        secondary_trigger::SINISTER_STRIKE, "legacy_triple_threat" );
      tt->legacy_is_triple_threat = true;
      extra_attack->legacy_triple_threat = tt;
      auto oh = p->get_secondary_trigger_action<legacy_triple_threat_oh_t>(
        secondary_trigger::SINISTER_STRIKE, "legacy_triple_threat_oh" );
      oh->mh = tt;
      extra_attack->legacy_triple_threat_oh = oh;
    }
  }

  void init() override
  {
    rogue_attack_t::init();

    // BracketSim: WEIGHTED BLADES (110211), the +45% Sinister Strike carried by the
    // EPIC stages of the rogue legendary chain - Fear/Vengeance and The
    // Sleeper/The Dreamer. The set is detected in player_t::init_special_effects()
    // and the 45% is stated there with its source, because 110211 is hollow in
    // this client.
    //
    // APPLIED IN init(), NOT IN THE CONSTRUCTOR. sim_t sequences
    // create_actions() BEFORE INIT_ACTOR_INIT_EFFECTS, so the flag is still
    // false while this action is being built; init() runs in
    // INIT_ACTOR_INIT_ACTIONS, after the set has been detected. Reading it in
    // the constructor silently did nothing and the epics tied the legendaries
    // to within 0.5%, which is how this was caught.
    if ( p()->weighted_blades_active )
      base_multiplier *= 1.45;

    if ( !is_secondary_action() )
    {
      add_child( extra_attack );
      if ( extra_attack->legacy_triple_threat )
        add_child( extra_attack->legacy_triple_threat );
      if ( extra_attack->legacy_triple_threat_oh )
        add_child( extra_attack->legacy_triple_threat_oh );
      add_child( p()->active.echoing_reprimand );
    }
  }

  // Legacy Azerite: Snake Eyes - damage per combo point spent on the last Slice and Dice, for 10 Sinister Strikes.
  double bonus_da( const action_state_t* s ) const override
  {
    return rogue_attack_t::bonus_da( s ) + p()->buffs.snake_eyes->check_value();
  }

  void execute() override
  {
    rogue_attack_t::execute();
    if ( result_is_hit( execute_state->result ) )
      p()->buffs.snake_eyes->decrement();
    trigger_unseen_blade( execute_state );
    trigger_opportunity( execute_state, extra_attack );
    p()->buffs.mid2_outlaw_4pc->trigger();
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );
    trigger_legacy_guile_charm( state );
    trigger_echoing_reprimand( state );
  }

  bool procs_main_gauche() const override
  { return true; }

  bool procs_blade_flurry() const override
  { return true; }
};

// Slice and Dice ===========================================================

struct slice_and_dice_t : public rogue_spell_t
{
  timespan_t precombat_seconds;

  slice_and_dice_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_spell_t( name, p, p->spell.slice_and_dice ),
    precombat_seconds( 0_s )
  {
    add_option( opt_timespan( "precombat_seconds", precombat_seconds ) );
    parse_options( options_str );

    harmful = false;
    dot_duration = timespan_t::zero();
    set_target( p );
  }

  timespan_t get_triggered_duration( int cp )
  {
    return ( cp + 1 ) * p()->buffs.slice_and_dice->data().duration();
  }

  void execute() override
  {
    rogue_spell_t::execute();

    trigger_restless_blades( execute_state );
    trigger_hand_of_fate( execute_state );

    int cp = cast_state( execute_state )->get_combo_points();
    timespan_t snd_duration = get_triggered_duration( cp );

    if ( precombat_seconds > 0_s && !p()->in_combat )
      snd_duration -= precombat_seconds;

    p()->buffs.slice_and_dice->trigger( snd_duration );

    // Legacy Azerite: Snake Eyes - Battle for Azeroth's Slice and Dice route (its Roll the Bones route spent combo
    // points, which Midnight's Roll the Bones no longer does): all stacks, worth the trait's value per point spent.
    if ( p()->azerite.snake_eyes.ok() )
      p()->buffs.snake_eyes->trigger( p()->buffs.snake_eyes->max_stack(), cp * p()->azerite.snake_eyes.value() );

    // Legacy Azerite: Paradise Lost rides along with Slice and Dice.
    if ( p()->azerite.paradise_lost.ok() )
      p()->buffs.paradise_lost->trigger( 1, buff_t::DEFAULT_VALUE(), -1.0, snd_duration );
  }

  bool ready() override
  {
    // Grand Melee prevents refreshing if there would be a reduction in the post-pandemic buff duration
    if ( p()->buffs.slice_and_dice->remains() > get_triggered_duration( as<int>( p()->current_effective_cp( false ) ) ) * 1.3 )
      return false;

    return rogue_spell_t::ready();
  }

  std::unique_ptr<expr_t> create_expression( util::string_view name_str ) override
  {
    if ( util::str_compare_ci( name_str, "refreshable" ) )
      return make_fn_expr( name_str, [ this ]() {
        return p()->buffs.slice_and_dice->remains() < get_triggered_duration( as<int>( p()->current_effective_cp( false ) ) ) * 0.3;
      } );

    return rogue_spell_t::create_expression( name_str );
  }
};

// Sprint ===================================================================

struct sprint_t : public rogue_spell_t
{
  sprint_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ):
    rogue_spell_t( name, p, p->spell.sprint, options_str )
  {
    harmful = callbacks = false;
    cooldown = p->cooldowns.sprint;
    set_target( p );
  }

  void execute() override
  {
    rogue_spell_t::execute();
    p()->buffs.sprint->trigger();
  }
};

// Shiv =====================================================================

struct shiv_t : public rogue_attack_t
{
  struct void_wave_t : public rogue_attack_t
  {
    void_wave_t( util::string_view name, rogue_t* p ) :
      rogue_attack_t( name, p, p->spec.mid3_assassination_2pc_attack )
    {
      aoe = -1;
      reduced_aoe_targets = data().effectN( 2 ).base_value();
    }

    void impact( action_state_t* state ) override
    {
      rogue_attack_t::impact( state );

      if ( state->result == RESULT_CRIT )
      {
        trigger_combo_point_gain( as<int>( p()->spec.mid3_assassination_2pc_energize->effectN( 1 ).base_value() ),
                                  p()->gains.mid3_assassination_2pc );
      }
    }
  };

  shiv_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->talent.rogue.shiv, options_str )
  {
    if ( p->legendary.tiny_toxic_blade )
    {
      base_multiplier *= 1.0 + p->find_spell( 340078 )->effectN( 1 ).percent();
      base_costs[ RESOURCE_ENERGY ] = 0.0;
    }
    if ( p->set_bonuses.mid3_assassination_2pc->ok() )
    {
      impact_action = p->get_background_action<void_wave_t>( "void_wave" );
      add_child( impact_action );
    }
  }

  bool procs_fatal_flourish() const override
  { return true; }

  bool procs_blade_flurry() const override
  { return true; }

  // BracketSim legacy compatibility: Well-Placed Steel (conduit 238).
  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );
    if ( p()->legacy_conduits.has( 238 ) && result_is_hit( state->result ) )
      td( state->target )->debuffs.legacy_well_placed_steel->trigger();
  }
};

// Vanish ===================================================================

struct vanish_t : public rogue_spell_t
{
  vanish_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_spell_t( name, p, p->spell.vanish, options_str )
  {
    harmful = false;
    set_target( p );
  }

  void execute() override
  {
    rogue_spell_t::execute();

    p()->buffs.vanish->trigger();
    trigger_master_of_shadows();

    // BracketSim legacy compatibility: Deathly Shadows.
    if ( p()->legendary.deathly_shadows )
    {
      p()->buffs.legacy_deathly_shadows->trigger();
      p()->resource_gain( RESOURCE_COMBO_POINT,
                          p()->find_spell( 341202 )->effectN( 4 ).base_value(),
                          p()->gains.legacy_deathly_shadows, this );
    }
  }

  bool ready() override
  {
    if ( p()->buffs.vanish->check() )
      return false;

    return rogue_spell_t::ready();
  }
};

// Stealth ==================================================================

struct stealth_t : public rogue_spell_t
{
  timespan_t precombat_seconds;

  stealth_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_spell_t( name, p, p->spell.stealth ),
    precombat_seconds( 0_s )
  {
    add_option( opt_timespan( "precombat_seconds", precombat_seconds ) );
    parse_options( options_str );
    harmful = false;
    set_target( p );
  }

  void execute() override
  {
    rogue_spell_t::execute();
    p()->buffs.stealth->trigger();
    trigger_master_of_shadows();

    if ( precombat_seconds > 0_s && !p()->in_combat )
    {
      p()->cooldowns.stealth->adjust( -precombat_seconds, false );
      p()->buffs.stealth->cooldown->adjust( -precombat_seconds, false ); // buff cd somehow seperate from skill cd
    }
  }

  bool ready() override
  {
    if ( p()->stealthed( STEALTH_BASIC | STEALTH_ROGUE ) )
      return false;

    if ( !p()->in_combat )
      return rogue_spell_t::ready(); // respect cd

    // Allow restealth for Dungeon sims against non-boss targets as Shadowmeld drops combat against trash.
    if ( ( p()->sim->fight_style == FIGHT_STYLE_DUNGEON_SLICE || p()->sim->fight_style == FIGHT_STYLE_DUNGEON_ROUTE ) &&
         p()->player_t::buffs.shadowmeld->check() && !p()->target->is_boss() )
      return rogue_spell_t::ready(); // respect cd

    if ( !p()->restealth_allowed )
      return false;

    if ( !p()->sim->target_non_sleeping_list.empty() )
      return false;

    return rogue_spell_t::ready();
  }
};

// Internal Bleeding ========================================================

struct internal_bleeding_t : public rogue_attack_t
{
  internal_bleeding_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spec.internal_bleeding_debuff )
  {
    affected_by.lethal_dose = true;
  }

  timespan_t composite_dot_duration( const action_state_t* s ) const override
  {
    timespan_t duration = rogue_attack_t::composite_dot_duration( s );
    duration *= 1.0 / cast_state( s )->get_exsanguinated_rate();
    return duration;
  }

  double composite_persistent_multiplier( const action_state_t* s ) const override
  {
    double m = rogue_attack_t::composite_persistent_multiplier( s );
    m *= std::max( 1, cast_state( s )->get_combo_points() );
    return m;
  }
};

// Kidney Shot ==============================================================

// BracketSim legacy compatibility: Shadowlands covenant abilities ==========
// Damage, cooldown, duration and resource gains all come from the covenant
// spells themselves, which still resolve in current client data.

struct legacy_echoing_reprimand_t : public rogue_attack_t
{
  int charges;

  legacy_echoing_reprimand_t( util::string_view name, rogue_t* p, util::string_view options_str = {} )
    : rogue_attack_t( name, p, p->legacy_covenant.echoing_reprimand, options_str ),
      // One Animacharged combo point, or four with Resounding Clarity - its
      // own spell's effect 1 carries the number.
      charges( p->legendary.resounding_clarity
                   ? as<int>( p->find_spell( 354837 )->effectN( 1 ).base_value() )
                   : 1 )
  {

    // BracketSim legacy compatibility: Reverberation (conduit 225) raises this
    // ability's damage.
    base_dd_multiplier *= 1.0 + p->legacy_conduits.percent( 225 );
  }

  void execute() override
  {
    rogue_attack_t::execute();

    // BracketSim legacy compatibility: the soulbind traits that ride this
    // covenant ability. The shared player_t layer owns them because they are
    // identical on every class bar a duration that tracks whatever ability
    // they ride; only the host and its cooldown are class knowledge.
    player->legacy_soulbinds.covenant_ability_cast( player, legacy_soulbind::COVENANT_KYRIAN,
                                            cooldown );

    // BracketSim legacy (25 Nov 2026 audit #48): the Animacharged combo point, as Shadowlands - every buff goes, then
    // one random 2 / 3 / 4 CP buff (all four with Resounding Clarity) for 45 s (9.2.7 sc_rogue.cpp:4678-4691). It used
    // to charge Midnight's Supercharger slots (+2 CP on any finisher, never cleared, no time limit).
    for ( buff_t* b : p()->buffs.legacy_echoing_reprimand )
      b->expire();
    if ( p()->legendary.resounding_clarity )
    {
      for ( buff_t* b : p()->buffs.legacy_echoing_reprimand )
        b->trigger();
    }
    else
    {
      p()->buffs.legacy_echoing_reprimand[ static_cast<unsigned>( rng().range( 0, 3 ) ) ]->trigger();
    }
    (void) charges;
  }
};

struct legacy_flagellation_lash_t : public rogue_attack_t
{
  legacy_flagellation_lash_t( util::string_view name, rogue_t* p )
    : rogue_attack_t( name, p, p->legacy_covenant.flagellation_lash )
  {
    background = true;

    // BracketSim legacy compatibility: Lashing Scars (229), the ranked half.
    // Effect 1 is a P_GENERIC damage modifier on Flagellation, and the lash is
    // where Flagellation's damage actually lands.
    base_dd_multiplier *= 1.0 + p->legacy_conduits.percent( 229 );
  }
};

struct legacy_flagellation_t : public rogue_attack_t
{
  // BracketSim legacy compatibility: Lashing Scars (conduit 229).
  int initial_lashes;

  legacy_flagellation_t( util::string_view name, rogue_t* p, util::string_view options_str = {} )
    : rogue_attack_t( name, p, p->legacy_covenant.flagellation, options_str ),
      initial_lashes( 0 )
  {
    if ( p->active.legacy_flagellation_lash )
      add_child( p->active.legacy_flagellation_lash );

    p->cooldowns.legacy_flagellation = cooldown;

    // BracketSim legacy compatibility: Lashing Scars (229) is two effects and
    // only ONE of them is ranked. Shadowlands read the extra lash count with
    // conduit->effectN( 2 ).base_value(), which reads the spell's own value
    // and deliberately bypasses the rank substitution - so it is a flat 4 at
    // every rank. Spell 341310 is not in Midnight, so that 4 comes from the
    // archived 9.2.7 row. The damage half IS ranked and is applied below.
    if ( p->legacy_conduits.has( 229 ) )
      initial_lashes = 4;
  }

  void execute() override
  {
    rogue_attack_t::execute();
    // BracketSim legacy compatibility: the soulbind traits that ride this
    // covenant ability. The shared player_t layer owns them because they are
    // identical on every class bar a duration that tracks whatever ability
    // they ride; only the host and its cooldown are class knowledge.
    player->legacy_soulbinds.covenant_ability_cast( player, legacy_soulbind::COVENANT_VENTHYR,
                                            cooldown );
    // The buff that persisted after the debuff ended is not modelled.
    p()->buffs.legacy_flagellation->trigger();

    // BracketSim legacy compatibility: Lashing Scars (229). Shadowlands noted
    // that the extra lashes arrive as if a finisher had been spent, delayed by
    // 0.75 s rather than instant, and stacked the buff with them. Copied as it
    // stood, including the delay.
    if ( initial_lashes > 0 && p()->active.legacy_flagellation_lash )
    {
      make_event( *sim, 0.75_s, [ this ]() {
        p()->buffs.legacy_flagellation->trigger( initial_lashes );
        for ( int i = 0; i < initial_lashes; i++ )
          p()->active.legacy_flagellation_lash->execute_on_target( target );
      } );
    }
  }
};

// BracketSim legacy compatibility: Sudden Fractures (conduit 227) gives the
// Serrated Bone Spike bleed a chance to deal its damage a second time. It is a
// separate action so the extra hits are reported on their own line rather than
// silently inflating the bleed, which is how SimulationCraft modelled it too.
//
// SimulationCraft built this from spell 341277, which Midnight does not ship.
// Nor does the bleed's own spell carry any direct damage - executing it as a
// direct hit deals exactly nothing, and a zero-damage action is left out of the
// report entirely, so the first attempt looked like the conduit was never read.
// The amount is therefore taken from the tick that triggered it, which is
// precisely what "deal its damage a second time" means.
struct legacy_sudden_fractures_t : public rogue_attack_t
{
  legacy_sudden_fractures_t( util::string_view name, rogue_t* p )
    : rogue_attack_t( name, p, p->legacy_covenant.serrated_bone_spike_dot )
  {
    background = true;
    // The duplicate is a single hit, not a second bleed, and it is a copy of an
    // amount that has already been rolled - so it neither crits again nor
    // takes another pass through the damage multipliers.
    dot_duration = 0_ms;
    may_crit = false;
    snapshot_flags = update_flags = 0;
  }

  bool procs_poison() const override
  { return false; }

  void execute() override
  {
    rogue_attack_t::execute();
  }
};

struct legacy_serrated_bone_spike_dot_t : public rogue_attack_t
{
  action_t* sudden_fractures;

  legacy_serrated_bone_spike_dot_t( util::string_view name, rogue_t* p )
    : rogue_attack_t( name, p, p->legacy_covenant.serrated_bone_spike_dot ),
      sudden_fractures( nullptr )
  {
    background = true;
    // The bleed's own data has no duration, matching "until they die".
    dot_duration = sim->expected_iteration_time > 0_ms ? sim->expected_iteration_time : 300_s;

    if ( p->legacy_conduits.has( 227 ) )
    {
      sudden_fractures = new legacy_sudden_fractures_t( "sudden_fractures", p );
      add_child( sudden_fractures );
    }
  }

  void tick( dot_t* d ) override
  {
    rogue_attack_t::tick( d );

    if ( sudden_fractures && rng().roll( p()->legacy_conduits.percent( 227 ) ) )
    {
      sudden_fractures->base_dd_min = sudden_fractures->base_dd_max =
          d->state->result_amount;
      sudden_fractures->execute_on_target( d->target );
    }
  }
};

struct legacy_serrated_bone_spike_t : public rogue_attack_t
{
  action_t* bleed;

  legacy_serrated_bone_spike_t( util::string_view name, rogue_t* p, util::string_view options_str = {} )
    : rogue_attack_t( name, p, p->legacy_covenant.serrated_bone_spike, options_str ),
      bleed( new legacy_serrated_bone_spike_dot_t( "serrated_bone_spike_dot", p ) )
  {
    add_child( bleed );
    // The spell carries no cooldown of its own any more, so effect 4 - the
    // recharge time - is used instead. 25 Nov 2026 audit #49: 3 charges, as in
    // both the 9.2.7 and the Midnight data for 328547.
    cooldown->duration = timespan_t::from_seconds( data().effectN( 4 ).base_value() );
    cooldown->charges = 3;

    // BracketSim legacy compatibility: Deathspike's own effects add the charges
    // and the extra target.
    if ( p->legendary.deathspike )
    {
      auto rune = p->find_spell( 354731 );
      cooldown->charges += as<int>( rune->effectN( 1 ).base_value() );
      aoe = 1 + as<int>( rune->effectN( 2 ).base_value() );
    }
    // 25 Nov 2026 audit #49: "1 combo point plus 1 additional per active bone spike" - granted in impact below.
    energize_type = action_energize::NONE;
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );
    bleed->execute_on_target( state->target );

    // 9.2.7 sc_rogue.cpp:4944-4969 (bugs off): the primary target's hit gives 1 + every spike now ticking, this one
    // included.
    if ( state->chain_target == 0 && result_is_hit( state->result ) )
    {
      int spikes = 0;
      for ( player_t* t : sim->target_non_sleeping_list )
        if ( dot_t* d = t->find_dot( "serrated_bone_spike_dot", p() ) )
          spikes += d->is_ticking();
      int base = as<int>( p()->find_spell( 328548 )->effectN( 1 ).base_value() );
      trigger_combo_point_gain( ( base > 0 ? base : 1 ) + spikes, p()->get_gain( "serrated_bone_spike" ) );
    }
  }

  void execute() override
  {
    rogue_attack_t::execute();

    // BracketSim legacy compatibility: the soulbind traits that ride this
    // covenant ability. The shared player_t layer owns them because they are
    // identical on every class bar a duration that tracks whatever ability
    // they ride; only the host and its cooldown are class knowledge.
    player->legacy_soulbinds.covenant_ability_cast( player, legacy_soulbind::COVENANT_NECROLORD,
                                            cooldown );
  }
};

// BracketSim legacy compatibility: Toxic Onslaught. Sepsis grants the two major
// cooldowns that are not native to the rogue's own spec, for effect 1's
// duration. Vendetta became Deathmark, so that is what the two specs that used
// to get Vendetta get.
struct legacy_sepsis_t : public rogue_attack_t
{
  struct legacy_sepsis_burst_t : public rogue_attack_t
  {
    legacy_sepsis_burst_t( util::string_view name, rogue_t* p )
      : rogue_attack_t( name, p, p->legacy_covenant.sepsis_burst )
    {
      background = true;
    }
  };

  action_t* burst;

  legacy_sepsis_t( util::string_view name, rogue_t* p, util::string_view options_str = {} )
    : rogue_attack_t( name, p, p->legacy_covenant.sepsis, options_str ),
      burst( new legacy_sepsis_burst_t( "sepsis_burst", p ) )
  {
    add_child( burst );
  }

  // BracketSim legacy compatibility: Septic Shock (conduit 228). The dot hits
  // much harder to begin with and decays by a tenth of that bonus with every
  // tick it deals. Copied from Shadowlands, which computed it exactly this way.
  //
  // Only effect 1 is ranked. Effect 2 - the per-tick decay - is a flat 10 at
  // every rank, read from the archived 9.2.7 row for spell 341309 because
  // Midnight does not ship it. Shadowlands read it the same way, through
  // conduit->effectN( 2 ).percent(), which bypasses the rank substitution.
  double composite_ta_multiplier( const action_state_t* state ) const override
  {
    double m = rogue_attack_t::composite_ta_multiplier( state );

    if ( p()->legacy_conduits.has( 228 ) )
    {
      // Midnight's rogue_td_t has no sepsis dot member - Sepsis is a legacy
      // covenant ability this port added, not a Midnight one - so the dot is
      // found on the action itself rather than through target data.
      const dot_t* dot = find_dot( state->target );
      const int tick = dot ? dot->current_tick : 1;
      const double reduction = ( tick - 1 ) * 0.10;
      m *= 1.0 + p()->legacy_conduits.percent( 228 ) * std::max( 1.0 - reduction, 0.0 );
    }

    return m;
  }

  void execute() override
  {
    rogue_attack_t::execute();
    // BracketSim legacy compatibility: the soulbind traits that ride this
    // covenant ability. The shared player_t layer owns them because they are
    // identical on every class bar a duration that tracks whatever ability
    // they ride; only the host and its cooldown are class knowledge.
    player->legacy_soulbinds.covenant_ability_cast( player, legacy_soulbind::COVENANT_NIGHT_FAE,
                                            cooldown );

    // BracketSim legacy compatibility: Toxic Onslaught (7478) is detected but
    // deliberately does nothing. It granted the two major cooldowns a rogue's
    // own spec does not have - Adrenaline Rush, Shadow Blades and what was then
    // Vendetta. In Midnight all three are built from spec talents an off-spec
    // rogue can never take, their buffs drive spec-only machinery (forcing them
    // across specs segfaults), and Deathmark's debuff is a no-op outside
    // Assassination. There is nothing here that can be modelled honestly.
  }

  void last_tick( dot_t* d ) override
  {
    rogue_attack_t::last_tick( d );
    burst->execute_on_target( d->target );
    // BracketSim legacy (12 Nov 2026, the author "do all 7"): the dot ran its full duration - one free stealth ability.
    p()->buffs.legacy_sepsis_stealth->trigger();

    // BracketSim legacy compatibility: Toxic Onslaught (7478), the other two specs' cooldowns for 10 sec.
    if ( p()->legendary.toxic_onslaught )
    {
      timespan_t t = timespan_t::from_millis( p()->find_spell( 354473 )->effectN( 1 ).base_value() );
      if ( t <= 0_ms )
        t = 10_s;
      auto spec = p()->specialization();
      if ( spec == ROGUE_ASSASSINATION || spec == ROGUE_SUBTLETY )
        p()->buffs.adrenaline_rush->extend_duration_or_trigger( t );
      if ( spec == ROGUE_ASSASSINATION || spec == ROGUE_OUTLAW )
        p()->buffs.shadow_blades->extend_duration_or_trigger( t );
      if ( spec == ROGUE_OUTLAW || spec == ROGUE_SUBTLETY )
        td( d->target )->debuffs.deathmark->extend_duration_or_trigger( t );
    }
  }
};

struct kidney_shot_t : public rogue_attack_t
{
  kidney_shot_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spell.kidney_shot, options_str )
  {
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );

    if ( !state->target->is_boss() )
    {
      if ( p()->active.internal_bleeding )
      {
        // 2023-10-05 -- Currently when triggerd by an ER cast, only uses base combo points
        p()->active.internal_bleeding->trigger_secondary_action( state->target,
                                                                 cast_state( state )->get_combo_points( p()->bugs ) );
      }

      if ( p()->talent.subtlety.umbral_edge->ok() )
      {
        trigger_shadow_clone( state, p()->active.shadow_clone_attack.eviscerate );
      }
    }
  }
};

// Cheap Shot ===============================================================

struct cheap_shot_t : public rogue_attack_t
{
  cheap_shot_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spell.cheap_shot, options_str )
  {
  }

  double cost() const override
  {
    double c = rogue_attack_t::cost();
    if ( p()->buffs.shot_in_the_dark->up() )
      return 0.0;
    return c;
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );
    trigger_find_weakness( state );
    legacy_trigger_akaari( p(), state ); // BracketSim legacy: Akaari's Soul Fragment (7124)

    if ( p()->talent.subtlety.umbral_edge->ok() )
    {
      trigger_shadow_clone( state, p()->active.shadow_clone_attack.shadowstrike );
    }
  }
};

// Doomblade ================================================================

// Note: Uses spell_t instead of rogue_spell_t to avoid action_state casting issues
struct doomblade_t : public residual_action::residual_periodic_action_t<spell_t>
{
  rogue_t* rogue;

  doomblade_t( util::string_view name, rogue_t* p ) :
    residual_action_t( name, p, p->spec.doomblade_debuff ), rogue( p )
  {
    dual = true;
  }

  double composite_da_multiplier( const action_state_t* state ) const override
  {
    double m = residual_action_t::composite_da_multiplier( state );

    // 2023-11-10 -- Doomblade is intended to be dynamically affected by Lethal Dose
    if ( rogue->talent.assassination.lethal_dose->ok() )
    {
      m *= 1.0 + ( rogue->talent.assassination.lethal_dose->effectN( 1 ).percent() *
                   rogue->get_target_data( state->target )->lethal_dose_count() );
    }

    return m;
  }
};

// Poison Bomb ==============================================================

struct poison_bomb_t : public rogue_attack_t
{
  poison_bomb_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spec.poison_bomb_damage )
  {
    aoe = -1;
  }
};

// Secondary Poisoning ======================================================

struct secondary_poisoning_t : public rogue_attack_t
{
  secondary_poisoning_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spec.secondary_poisoning_damage )
  {
  }
};

// Caustic Spatter ==========================================================

struct caustic_spatter_t : public rogue_attack_t
{
  caustic_spatter_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spec.caustic_spatter_damage )
  {
    aoe = -1;
    reduced_aoe_targets = p->spec.caustic_spatter_buff->effectN( 2 ).base_value();
    target_filter_callback = secondary_targets_only();
  }

  void init() override
  {
    rogue_attack_t::init();
    snapshot_flags |= STATE_TGT_MUL_DA;
  }

  bool procs_poison() const override
  { return false; }

  bool procs_caustic_spatter() const override
  { return false; }
};

// Poisoned Knife ===========================================================

struct poisoned_knife_t : public rogue_attack_t
{
  poisoned_knife_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spec.poisoned_knife, options_str )
  {
  }

  double composite_poison_flat_modifier( const action_state_t* ) const override
  { return 1.0; }

  bool procs_seal_fate() const override
  { return false; }
};

// Thistle Tea ==============================================================

struct thistle_tea_t : public rogue_spell_t
{
  double precombat_seconds;

  thistle_tea_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_spell_t( name, p, p->spell.thistle_tea ),
    precombat_seconds( 0.0 )
  {
    add_option( opt_float( "precombat_seconds", precombat_seconds ) );
    parse_options( options_str );

    harmful = false;
    energize_type = action_energize::ON_CAST;

    // If Thistle Tea is not actually in the APL, use the thistle_tea_auto data instead
    if ( !util::str_compare_ci( name, "thistle_tea" ) && !p->find_action( "thistle_tea" ) )
    {
      p->cooldowns.thistle_tea->duration = cooldown->duration;
      p->cooldowns.thistle_tea->charges = cooldown->charges;
    }

    cooldown = p->cooldowns.thistle_tea;
    set_target( p );
  }

  void execute() override
  {
    rogue_spell_t::execute();

    if ( precombat_seconds && !p()->in_combat )
    {
      p()->cooldowns.thistle_tea->adjust( -timespan_t::from_seconds( precombat_seconds ), false );
    }

    // Manually inject the auto-trigger Thistle Tea into the sample sequence for visibility
    if ( background )
    {
      p()->sequence_add(this, this->target);
    }
  }
};

// Keep it Rolling ==========================================================

struct keep_it_rolling_t : public rogue_spell_t
{
  keep_it_rolling_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_spell_t( name, p, p->talent.outlaw.keep_it_rolling, options_str )
  {
    harmful = false;
    set_target( p );
  }

  void execute() override
  {
    rogue_spell_t::execute();
    trigger_keep_it_rolling();
  }
};

// Preparation ==============================================================

struct preparation_t : public rogue_spell_t
{
  preparation_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_spell_t( name, p, p->talent.outlaw.preparation, options_str )
  {
    harmful = false;
    set_target( p );
  }

  void execute() override
  {
    rogue_spell_t::execute();

    p()->cooldowns.adrenaline_rush->reset( false );
    p()->cooldowns.between_the_eyes->reset( false );
    p()->cooldowns.blade_flurry->reset( false );
    p()->cooldowns.killing_spree->reset( false );
    if ( !p()->is_ptr() )
      p()->cooldowns.blade_rush->reset( false );
  }
};

// Goremaw's Bite ===========================================================

struct goremaws_bite_t : public rogue_attack_t
{
  struct goremaws_bite_finisher_damage_t : public rogue_attack_t
  {
    target_filter_callback_t goremaws_bite_targets_only()
    {
      return [ & ]( const action_t*, player_t* target ) {
        return p()->get_target_data( target )->dots.goremaws_bite->is_ticking();
      };
    }

    goremaws_bite_finisher_damage_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
      rogue_attack_t( name, p, p->spec.goremaws_bite_finisher_damage, options_str )
    {
      aoe = -1;
      split_aoe_damage = true;
      dual = true;
      callbacks = false;
      target_filter_callback = goremaws_bite_targets_only();
      base_multiplier = p->spec.goremaws_bite_finisher_debuff->effectN( 1 ).percent();
      affected_by.residual_shadow_multiplier = true;
    }

    bool procs_shadow_blades_damage() const override
    { return false; }
  };

  struct goremaws_bite_dot_t : public rogue_attack_t
  {
    goremaws_bite_dot_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
      rogue_attack_t( name, p, p->talent.subtlety.goremaws_bite->effectN( 2 ).trigger(), options_str )
    {
      dual = true;
      aoe = 1; // Spell data has chain_targets, ignore this so we ensure the DoT is on the same targets
    }

    double composite_crit_chance() const override
    {
      if ( !p()->bugs )
      {
        return rogue_attack_t::composite_crit_chance();
      }

      // 2026-08-03 -- Due to strange spell typing, only appears to benefit from generic crit
      return p()->current.all_crit;
    }

    dot_t* get_dot( player_t* t ) override
    { return td( t )->dots.goremaws_bite; }

    bool procs_poison() const override
    { return false; }
  };

  struct goremaws_bite_damage_t : public rogue_attack_t
  {
    goremaws_bite_damage_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
      rogue_attack_t( name, p, p->talent.subtlety.goremaws_bite->effectN( 1 ).trigger(), options_str )
    {
      dual = true;
      impact_action = p->get_background_action<goremaws_bite_dot_t>( "goremaws_bite_dot" );
    }

    bool procs_poison() const override
    { return false; }
  };

  goremaws_bite_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->talent.subtlety.goremaws_bite, options_str )
  {
    impact_action = p->get_background_action<goremaws_bite_damage_t>( "goremaws_bite_damage" );
    impact_action->stats = stats;
    impact_action->impact_action->stats = stats;
    add_child( impact_action );

    // 2026-08-05 -- Still procs some energize effects like Premeditation and Shadow Techniques
    if ( p->bugs )
    {
      energize_type = action_energize::ON_HIT;
      energize_resource = RESOURCE_COMBO_POINT;
      energize_amount = 0;
    }
  }

  void init_finished() override
  {
    rogue_attack_t::init_finished();
    add_child( p()->active.goremaws_bite );
    stats->school = SCHOOL_SHADOWSTRIKE; // Fix HTML Reporting
  }

  // 2026-08-01 -- TOCHECK: Still triggers this even though it is not a generator
  rogue_attack_t* shadow_clone_attack() const override
  { return p()->active.shadow_clone_attack.goremaws_bite; }
};

// Echoing Reprimand ========================================================

struct echoing_reprimand_t : public rogue_attack_t
{
  echoing_reprimand_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spell.echoing_reprimand_damage )
  {
  }

  void execute() override
  {
    rogue_attack_t::execute();
    p()->buffs.echoing_reprimand->expire();
  }
};

// Deathstalker =============================================================

struct deathstalkers_mark_t : public rogue_attack_t
{
  deathstalkers_mark_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spell.deathstalkers_mark_damage )
  {
  }

  void init() override
  {
    rogue_attack_t::init();
    add_child( p()->active.deathstalker.mass_casualty );
  }
};

struct mass_casualty_t : public rogue_attack_t
{
  target_filter_callback_t secondary_rupture_targets_only()
  {
    return [ & ]( const action_t* action, player_t* target ) {
      return target != action->target && p()->get_target_data( target )->dots.rupture->is_ticking();
    };
  }

  mass_casualty_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spell.mass_casualty_damage )
  {
    aoe = -1;
    reduced_aoe_targets = data().effectN( 2 ).base_value();

    if ( p->specialization() == ROGUE_ASSASSINATION )
    {
      base_multiplier *= p->talent.deathstalker.mass_casualty->effectN( 1 ).percent();
      target_filter_callback = secondary_rupture_targets_only();
    }
    else
    {
      base_multiplier *= p->talent.deathstalker.mass_casualty->effectN( 2 ).percent();
      target_filter_callback = secondary_targets_only();
    }
  }

  void execute() override
  {
    // Always invalidate the target cache when using the Rupture callback filter
    if ( target_filter_callback )
    {
      target_cache.is_valid = false;
    }

    rogue_attack_t::execute();
  }
};

struct hunt_them_down_t : public rogue_attack_t
{
  hunt_them_down_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spell.hunt_them_down_damage )
  {
    p->auto_attack->add_child( this );
  }
};

struct singular_focus_t : public rogue_attack_t
{
  singular_focus_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spell.singular_focus_damage )
  {
    callbacks = false;
  }

  bool procs_caustic_spatter() const override
  { return false; }

  bool procs_shadow_blades_damage() const override
  { return false; }
};

// Fatebound ================================================================

// Note:: Dummy Hand of Fate container spell for reporting purposes, not functional!
struct hand_of_fate_t : public rogue_attack_t
{
  hand_of_fate_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->talent.fatebound.hand_of_fate )
  {
    background = true;
    add_child( p->active.fatebound.fatebound_coin_tails );
  }
};

struct fatebound_coin_tails_t : public rogue_attack_t
{
  fatebound_coin_tails_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spell.fatebound_coin_tails )
  {
    affected_by.zoldyck_insignia = true; // 2026-01-04 -- Noted in Midnight patch notes
  }

  double action_multiplier() const override
  {
    auto m = rogue_attack_t::action_multiplier();

    auto stacks = p()->buffs.fatebound_coin_tails->total_stack();
    m *= 1.0 + ( stacks * p()->spell.fatebound_coin_tails_buff->effectN( 1 ).percent() );

    if ( p()->buffs.fatebound_lucky_coin->check() )
    {
      m *= 1.0 + p()->spell.fatebound_lucky_coin_buff->effectN( 3 ).percent();
    }

    return m;
  }

  void execute() override
  {
    rogue_attack_t::execute();
    // Tail buff is always incremented after its damage instance
    p()->buffs.fatebound_coin_tails->increment();
  }

  bool procs_blade_flurry() const override
  { return true; }

  bool procs_poison() const override
  { return true; }

  // 2026-04-26 -- Logs indicate that tails crits currently trigger Seal Fate
  bool procs_seal_fate() const override
  { return p()->bugs; }
};

// Trickster ================================================================

struct unseen_blade_t : public rogue_attack_t
{
  unseen_blade_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spell.unseen_blade )
  {
  }

  void execute() override
  {
    rogue_attack_t::execute();
    p()->buffs.escalating_blade->trigger();
  }

  void impact( action_state_t* state ) override
  {
    rogue_attack_t::impact( state );

    trigger_fazed( state );

    if ( p()->talent.trickster.flawless_form->ok() )
    {
      p()->buffs.flawless_form->execute();
    }
  }

  bool procs_main_gauche() const override
  { return true; }

  bool procs_blade_flurry() const override
  { return true; }

  bool procs_nimble_flurry() const override
  { return true; }
};

struct nimble_flurry_t : public rogue_attack_t
{
  nimble_flurry_t( util::string_view name, rogue_t* p ) :
    rogue_attack_t( name, p, p->spell.nimble_flurry_damage )
  {
    aoe = as<int>( p->talent.trickster.nimble_flurry->effectN( 2 ).base_value() );
    affected_by.fazed_damage = true; // 2025-08-11 -- Not in whitelist or spell data
    target_filter_callback = secondary_targets_only();
  }

  // Currently does not trigger on either side, which is likely a bug
  bool procs_shadow_blades_damage() const override
  { return false; }
};

struct coup_de_grace_t : public rogue_attack_t
{
  struct coup_de_grace_shadow_clone_t : public shadow_clone_t
  {
    coup_de_grace_shadow_clone_t( util::string_view name, rogue_t* p, const spell_data_t* s ) :
      shadow_clone_t( name, p, s )
    {
      affected_by.lingering_shadow.direct = p->set_bonuses.mid2_subtlety_4pc->ok();
      affected_by.lingering_shadow.direct_percent = p->set_bonuses.mid2_subtlety_4pc->effectN( 1 ).percent();
    }

    bool procs_nimble_flurry() const override
    { return true; }
  };

  struct coup_de_grace_bonus_t : public rogue_attack_t
  {
    coup_de_grace_bonus_t( util::string_view name, rogue_t* p, const spell_data_t* s ) :
      rogue_attack_t( name, p, s )
    {
      dual = true;
      affected_by.lingering_shadow.direct = p->set_bonuses.mid2_subtlety_4pc->ok();
      affected_by.lingering_shadow.direct_percent = p->set_bonuses.mid2_subtlety_4pc->effectN( 1 ).percent();
      affected_by.mid1_subtlety_2pc = true;

      if ( p->talent.subtlety.shadowed_finishers->ok() )
      {
        // Spell has the full damage coefficient and is modified via talent scripting
        base_multiplier *= p->talent.subtlety.shadowed_finishers->effectN( 1 ).percent();
      }
    }

    double combo_point_da_multiplier( const action_state_t* state ) const override
    {
      return static_cast<double>( cast_state( state )->get_combo_points() );
    }

    bool procs_nimble_flurry() const override
    { return true; }

    bool procs_danse_macabre() const override
    { return false; }
  };

  struct coup_de_grace_damage_t : public rogue_attack_t
  {
    coup_de_grace_bonus_t* bonus_attack;

    coup_de_grace_damage_t( util::string_view name, rogue_t* p, const spell_data_t* s, const spell_data_t* bonus = nullptr ) :
      rogue_attack_t( name, p, s ),
      bonus_attack( nullptr )
    {
      affected_by.lingering_shadow.direct = p->set_bonuses.mid2_subtlety_4pc->ok();
      affected_by.lingering_shadow.direct_percent = p->set_bonuses.mid2_subtlety_4pc->effectN( 1 ).percent();
      affected_by.mid1_subtlety_2pc = true;

      if ( p->talent.subtlety.shadowed_finishers->ok() )
      {
        auto formatted_name = fmt::format( "eviscerate_{}", name );
        util::replace_all( formatted_name, "damage", "bonus" );
        bonus_attack = p->get_secondary_trigger_action<coup_de_grace_bonus_t>(
          secondary_trigger::SHADOWED_FINISHERS, formatted_name, bonus );
      }
    }

    double combo_point_da_multiplier( const action_state_t* state ) const override
    {
      return cast_state( state )->get_combo_points();
    }

    void impact( action_state_t* state ) override
    {
      rogue_attack_t::impact( state );

      if ( bonus_attack && p()->buffs.find_weakness->up() && result_is_hit( state->result ) )
      {
        bonus_attack->trigger_secondary_action( state->target, cast_state( state )->get_combo_points() );
      }
    }

    bool procs_main_gauche() const override
    { return true; }

    bool procs_blade_flurry() const override
    { return true; }

    bool procs_nimble_flurry() const override
    { return true; }

    bool procs_danse_macabre() const override
    { return false; }
  };

  std::vector<coup_de_grace_damage_t*> attacks;

  coup_de_grace_t( util::string_view name, rogue_t* p, util::string_view options_str = {} ) :
    rogue_attack_t( name, p, p->spell.coup_de_grace, options_str )
  {
    if ( attacks.empty() )
    {
      attacks.push_back( p->get_secondary_trigger_action<coup_de_grace_damage_t>(
        secondary_trigger::COUP_DE_GRACE, fmt::format( "{}_damage", name ),
        p->spell.coup_de_grace_damage_1, p->spell.coup_de_grace_damage_bonus_1 ) );
      attacks.push_back( p->get_secondary_trigger_action<coup_de_grace_damage_t>(
        secondary_trigger::COUP_DE_GRACE, fmt::format( "{}_damage_2", name ),
        p->spell.coup_de_grace_damage_2, p->spell.coup_de_grace_damage_bonus_2 ) );
      attacks.push_back( p->get_secondary_trigger_action<coup_de_grace_damage_t>(
        secondary_trigger::COUP_DE_GRACE, fmt::format( "{}_damage_3", name ),
        p->spell.coup_de_grace_damage_3, p->spell.coup_de_grace_damage_bonus_3 ) );
    }
  }

  void init_finished() override
  {
    rogue_attack_t::init_finished();

    // Merge attacks for reporting display and DPET purposes
    for ( auto& attack : attacks )
    {
      attack->stats = stats;
      if ( attack->bonus_attack && attack->bonus_attack != attacks.front()->bonus_attack )
      {
        attack->bonus_attack->stats = attacks.front()->bonus_attack->stats;
      }
    }

    add_child( attacks.front()->bonus_attack );
    add_child( p()->active.scoundrel_strike.coup_de_grace );
  }

  void snapshot_state( action_state_t* state, result_amount_type rt ) override
  {
    rogue_attack_t::snapshot_state( state, rt );

    // Adjust the CP in the action state so it works with Relentless Strikes, etc.
    auto rs = cast_state( state );
    const int trigger_cp = rs->get_combo_points() + as<int>( p()->talent.trickster.coup_de_grace->effectN( 3 ).base_value() );
    rs->set_combo_points( rs->get_combo_points( true ), trigger_cp );
  }

  void execute() override
  {
    rogue_attack_t::execute();

    // Extra Flawless Form stacks are currently granted prior to the impact, so self-affecting
    // Use Execute() instead of Trigger() to avoid async stack trigger aura delay
    if ( p()->get_target_data( execute_state->target )->debuffs.fazed->check() )
    {
      p()->buffs.flawless_form->execute( as<int>( p()->talent.trickster.coup_de_grace->effectN( 2 ).base_value() ) );
    }

    // Includes the adjusted bonus CP from snapshot_state above
    const int trigger_cp = cast_state( execute_state )->get_combo_points();
    attacks[ 0 ]->trigger_secondary_action( execute_state->target, trigger_cp );
    attacks[ 1 ]->trigger_secondary_action( execute_state->target, trigger_cp, 300_ms );
    attacks[ 2 ]->trigger_secondary_action( execute_state->target, trigger_cp, 1_s );

    trigger_restless_blades( execute_state );
    trigger_cut_to_the_chase( execute_state );
    trigger_palmed_bullets( execute_state );
    trigger_scoundrel_strike( execute_state, p()->active.scoundrel_strike.coup_de_grace );

    p()->buffs.escalating_blade->expire();
  }

  bool ready() override
  {
    if ( p()->talent.trickster.coup_de_grace->ok() && p()->buffs.escalating_blade->at_max_stacks() )
      return rogue_attack_t::ready();

    return false;
  }

  bool procs_main_gauche() const override
  { return true; }

  bool has_amount_result() const override
  { return true; }

  bool consumes_supercharger() const override
  { return true; }

  rogue_attack_t* shadow_clone_attack() const override
  { return p()->active.shadow_clone_attack.coup_de_grace; }
};

// ==========================================================================
// Cancel AutoAttack
// ==========================================================================

struct cancel_autoattack_t : public action_t
{
  rogue_t* rogue;
  cancel_autoattack_t( rogue_t* rogue_, util::string_view options_str = {} ) :
    action_t( ACTION_OTHER, "cancel_autoattack", rogue_ ),
    rogue( rogue_ )
  {
    parse_options( options_str );
    set_target( rogue );
    trigger_gcd = timespan_t::zero();
  }

  result_e calculate_result( action_state_t* ) const override
  { return RESULT_HIT; }

  block_result_e calculate_block_result( action_state_t* ) const override
  { return BLOCK_RESULT_UNBLOCKED; }

  void execute() override
  {
    action_t::execute();
    rogue->cancel_auto_attacks();
  }

  bool ready() override
  {
    if ( ( rogue->main_hand_attack && rogue->main_hand_attack->execute_event ) ||
         ( rogue->off_hand_attack && rogue->off_hand_attack->execute_event ) )
    {
      return action_t::ready();
    }

    return false;
  }
};

// ==========================================================================
// Experimental weapon swapping
// ==========================================================================

struct weapon_swap_t : public action_t
{
  enum swap_slot_e
  {
    SWAP_MAIN_HAND,
    SWAP_OFF_HAND,
    SWAP_BOTH
  };

  std::string slot_str, swap_to_str;

  swap_slot_e swap_type;
  current_weapon_e swap_to_type;
  rogue_t* rogue;

  weapon_swap_t( rogue_t* rogue_, util::string_view options_str ) :
    action_t( ACTION_OTHER, "weapon_swap", rogue_ ),
    swap_type( SWAP_MAIN_HAND ), swap_to_type( WEAPON_SECONDARY ),
    rogue( rogue_ )
  {
    may_miss = may_crit = may_dodge = may_parry = may_glance = callbacks = harmful = false;
    
    set_target( rogue );

    add_option( opt_string( "slot", slot_str ) );
    add_option( opt_string( "swap_to", swap_to_str ) );

    parse_options( options_str );

    if ( slot_str.empty() )
    {
      background = true;
    }
    else if ( util::str_compare_ci( slot_str, "main" ) ||
              util::str_compare_ci( slot_str, "main_hand" ) )
    {
      swap_type = SWAP_MAIN_HAND;
    }
    else if ( util::str_compare_ci( slot_str, "off" ) ||
              util::str_compare_ci( slot_str, "off_hand" ) )
    {
      swap_type = SWAP_OFF_HAND;
    }
    else if ( util::str_compare_ci( slot_str, "both" ) )
    {
      swap_type = SWAP_BOTH;
    }

    if ( util::str_compare_ci( swap_to_str, "primary" ) )
    {
      swap_to_type = WEAPON_PRIMARY;
    }
    else if ( util::str_compare_ci( swap_to_str, "secondary" ) )
    {
      swap_to_type = WEAPON_SECONDARY;
    }

    if ( swap_type != SWAP_BOTH )
    {
      if ( ! rogue -> weapon_data[ swap_type ].item_data[ swap_to_type ] )
      {
        background = true;
        sim->errorf( "Player %s weapon_swap: No weapon info for %s/%s",
                     player->name(), slot_str.c_str(), swap_to_str.c_str() );
      }
    }
    else
    {
      if ( ! rogue -> weapon_data[ WEAPON_MAIN_HAND ].item_data[ swap_to_type ] ||
           ! rogue -> weapon_data[ WEAPON_OFF_HAND ].item_data[ swap_to_type ] )
      {
        background = true;
        sim->errorf( "Player %s weapon_swap: No weapon info for %s/%s",
                     player->name(), slot_str.c_str(), swap_to_str.c_str() );
      }
    }
  }

  result_e calculate_result( action_state_t* ) const override
  { return RESULT_HIT; }

  block_result_e calculate_block_result( action_state_t* ) const override
  { return BLOCK_RESULT_UNBLOCKED; }

  void execute() override
  {
    action_t::execute();

    if ( swap_type == SWAP_MAIN_HAND )
    {
      rogue -> swap_weapon( WEAPON_MAIN_HAND, swap_to_type );
    }
    else if ( swap_type == SWAP_OFF_HAND )
    {
      rogue -> swap_weapon( WEAPON_OFF_HAND, swap_to_type );
    }
    else if ( swap_type == SWAP_BOTH )
    {
      rogue -> swap_weapon( WEAPON_MAIN_HAND, swap_to_type );
      rogue -> swap_weapon( WEAPON_OFF_HAND, swap_to_type );
    }

    rogue->invalidate_cache( CACHE_WEAPON_DPS );
  }

  bool ready() override
  {
    if ( swap_type == SWAP_MAIN_HAND &&
         rogue -> weapon_data[ WEAPON_MAIN_HAND ].current_weapon == swap_to_type )
    {
      return false;
    }
    else if ( swap_type == SWAP_OFF_HAND &&
              rogue -> weapon_data[ WEAPON_OFF_HAND ].current_weapon == swap_to_type )
    {
      return false;
    }
    else if ( swap_type == SWAP_BOTH &&
              rogue -> weapon_data[ WEAPON_MAIN_HAND ].current_weapon == swap_to_type &&
              rogue -> weapon_data[ WEAPON_OFF_HAND ].current_weapon == swap_to_type )
    {
      return false;
    }

    return action_t::ready();
  }

};

} // end namespace actions

// ==========================================================================
// Expressions
// ==========================================================================

// rogue_attack_t::create_expression =========================================

template<typename Base>
std::unique_ptr<expr_t> actions::rogue_action_t<Base>::create_expression( util::string_view name_str )
{
  if ( util::str_compare_ci( name_str, "cp_gain" ) )
  {
    return make_mem_fn_expr( "cp_gain", *this, &base_t::generate_cp );
  }
  // Garrote and Rupture and APL lines using "exsanguinated"
  // TODO: Add Internal Bleeding (not the same id as Kidney Shot)
  else if ( util::str_compare_ci( name_str, "exsanguinated" ) && 
    ( ab::data().id() == 703 || ab::data().id() == 1943 ) )
  {
    return make_fn_expr( name_str, [ this ]() {
      dot_t* d = ab::get_dot( ab::target );
      return d->is_ticking() && cast_state( d->state )->is_exsanguinated();
    } );
  }
  else if ( util::str_compare_ci( name_str, "exsanguinated_rate" ) &&
    ( ab::data().id() == 703 || ab::data().id() == 1943 ) )
  {
    return make_fn_expr( name_str, [ this ]() {
      dot_t* d = ab::get_dot( ab::target );
      return d->is_ticking() ? cast_state( d->state )->get_exsanguinated_rate() : 1.0;
    } );
  }
  else if ( util::str_compare_ci( name_str, "will_lose_exsanguinate" ) &&
    ( ab::data().id() == 703 || ab::data().id() == 1943 ) )
  {
    return make_fn_expr( name_str, [ this ]() {
      dot_t* d = ab::get_dot( ab::target );
      double refresh_rate = 1.0;
      return d->is_ticking() && cast_state( d->state )->get_exsanguinated_rate() > refresh_rate;
    } );
  }
  else if ( name_str == "effective_combo_points" )
  {
    return make_fn_expr( name_str, [ this ]() { return p()->current_effective_cp( consumes_supercharger(), true ); } );
  }

  return ab::create_expression( name_str );
}

// ==========================================================================
// Secondary weapon handling
// ==========================================================================

weapon_slot_e weapon_info_t::slot() const
{
  if ( item_data[ WEAPON_PRIMARY ] -> slot == SLOT_MAIN_HAND )
  {
    return WEAPON_MAIN_HAND;
  }
  else
  {
    return WEAPON_OFF_HAND;
  }
}

void weapon_info_t::callback_state( current_weapon_e weapon, bool state )
{
  sim_t* sim = item_data[ WEAPON_PRIMARY ]->sim;
  for ( size_t i = 0, end = cb_data[ weapon ].size(); i < end; ++i )
  {
    if ( state )
    {
      cb_data[ weapon ][ i ]->activate();
      if ( cb_data[ weapon ][ i ]->rppm )
      {
        cb_data[ weapon ][ i ]->rppm->set_accumulated_blp( timespan_t::zero() );
        cb_data[ weapon ][ i ]->rppm->set_last_trigger_attempt( sim->current_time() );
      }
      sim->print_debug( "{} enabling callback {} on {}", *item_data[ WEAPON_PRIMARY ]->player,
                        cb_data[ weapon ][ i ]->effect, *item_data[ weapon ] );
    }
    else
    {
      cb_data[ weapon ][ i ] -> deactivate();
      sim->print_debug( "{} disabling callback {} on {}", *item_data[ WEAPON_PRIMARY ]->player,
                        cb_data[ weapon ][ i ]->effect, *item_data[ weapon ] );
    }
  }
}

void weapon_info_t::initialize()
{
  if ( initialized )
  {
    return;
  }

  rogue_t* rogue = debug_cast<rogue_t*>( item_data[ WEAPON_PRIMARY ] -> player );

  // Compute stats and initialize the callback data for the weapon. This needs to be done
  // reasonably late (currently in weapon_swap_t action init) to ensure that everything has been
  // initialized.
  if ( item_data[ WEAPON_PRIMARY ] )
  {
    // Find primary weapon callbacks from the actor list of all callbacks
    for ( size_t i = 0; i < item_data[ WEAPON_PRIMARY ] -> parsed.special_effects.size(); ++i )
    {
      special_effect_t* effect = item_data[ WEAPON_PRIMARY ] -> parsed.special_effects[ i ];

      for ( auto* callback : rogue->callbacks.all_callbacks )
      {
        dbc_proc_callback_t* cb = debug_cast<dbc_proc_callback_t*>( callback );

        if ( &( cb -> effect ) == effect )
        {
          cb_data[ WEAPON_PRIMARY ].push_back( cb );
        }
      }
    }

    // Pre-compute primary weapon stats
    for ( stat_e i = STAT_NONE; i < STAT_MAX; i++ )
    {
      stats_data[ WEAPON_PRIMARY ].add_stat( rogue -> convert_hybrid_stat( i ),
                                             item_data[ WEAPON_PRIMARY ] -> stats.get_stat( i ) );
    }
  }

  if ( item_data[ WEAPON_SECONDARY ] )
  {
    // Find secondary weapon callbacks from the actor list of all callbacks
    for ( size_t i = 0; i < item_data[ WEAPON_SECONDARY ] -> parsed.special_effects.size(); ++i )
    {
      special_effect_t* effect = item_data[ WEAPON_SECONDARY ] -> parsed.special_effects[ i ];

      for (auto & callback : rogue -> callbacks.all_callbacks)
      {
        dbc_proc_callback_t* cb = debug_cast<dbc_proc_callback_t*>( callback );

        if ( &( cb -> effect ) == effect )
        {
          cb_data[ WEAPON_SECONDARY ].push_back( cb );
        }
      }
    }

    // Pre-compute secondary weapon stats
    for ( stat_e i = STAT_NONE; i < STAT_MAX; i++ )
    {
      stats_data[ WEAPON_SECONDARY ].add_stat( rogue -> convert_hybrid_stat( i ),
                                               item_data[ WEAPON_SECONDARY ] -> stats.get_stat( i ) );
    }

    if ( item_data[ WEAPON_SECONDARY ] )
    {
      std::string prefix = slot() == WEAPON_MAIN_HAND ? "_mh" : "_oh";

      secondary_weapon_uptime = make_buff( rogue, "secondary_weapon" + prefix );
    }
  }

  initialized = true;
}

void weapon_info_t::reset()
{
  rogue_t* rogue = debug_cast<rogue_t*>( item_data[ WEAPON_PRIMARY ] -> player );

  // Reset swaps back to primary weapon for the slot
  rogue -> swap_weapon( slot(), WEAPON_PRIMARY, false );

  // .. and always deactivates secondary weapon callback(s).
  callback_state( WEAPON_SECONDARY, false );
}

namespace buffs {
// ==========================================================================
// Buffs
// ==========================================================================

struct adrenaline_rush_t : public rogue_buff_t
{
  adrenaline_rush_t( rogue_t* p ) :
    rogue_buff_t( p, "adrenaline_rush",
                  ( !p->talent.outlaw.adrenaline_rush->ok() && p->legendary.toxic_onslaught )
                      ? p->find_spell( 13750 ) : p->talent.outlaw.adrenaline_rush.spell() )
  {
    set_cooldown( timespan_t::zero() );
    set_default_value_from_effect_type( A_MOD_RANGED_AND_MELEE_AUTO_ATTACK_SPEED );
    set_affects_regen( true );
    add_invalidate( CACHE_AUTO_ATTACK_SPEED );
  }

  void start( int stacks, double value, timespan_t duration ) override
  {
    buff_t::start( stacks, value, duration );

    rogue_t* rogue = debug_cast<rogue_t*>( source );
    rogue->resources.temporary[ RESOURCE_ENERGY ] += data().effectN( 6 ).base_value();
    rogue->recalculate_resource_max( RESOURCE_ENERGY );

    if ( rogue->talent.outlaw.improved_adrenaline_rush->ok() )
    {
      const double cp_gain = rogue->resources.max[ RESOURCE_COMBO_POINT ];
      rogue->resource_gain( RESOURCE_COMBO_POINT, cp_gain, rogue->gains.improved_adrenaline_rush );
    }
  }

  void expire_override(int expiration_stacks, timespan_t remaining_duration ) override
  {
    buff_t::expire_override( expiration_stacks, remaining_duration );

    rogue_t* rogue = debug_cast<rogue_t*>( source );
    rogue->resources.temporary[ RESOURCE_ENERGY ] -= data().effectN( 6 ).base_value();
    rogue->recalculate_resource_max( RESOURCE_ENERGY, rogue->gains.adrenaline_rush_expiry );
  }
};

struct blade_flurry_t : public rogue_buff_t
{
  rogue_t* p;

  blade_flurry_t( rogue_t* p ) :
    rogue_buff_t( p, "blade_flurry", p->spec.blade_flurry ),
    p( p )
  {
    set_cooldown( timespan_t::zero() );
    set_default_value_from_effect( 2 );
    set_refresh_behavior( buff_refresh_behavior::DURATION );
  }

  // Legacy Azerite: Keep Your Wits About You lasts while Blade Flurry does (as in Battle for Azeroth).
  void expire_override( int expiration_stacks, timespan_t remaining_duration ) override
  {
    rogue_buff_t::expire_override( expiration_stacks, remaining_duration );
    p->buffs.keep_your_wits_about_you->expire();
  }
};

struct subterfuge_t : public buff_t
{
  rogue_t* rogue;

  subterfuge_t( rogue_t* r ) :
    buff_t( r, "subterfuge", r->spell.subterfuge_buff ),
    rogue( r )
  {
  }
};

template <typename BuffBase>
struct stealth_like_buff_t : public BuffBase
{
  using base_t = stealth_like_buff_t<BuffBase>;
  rogue_t* rogue;

  stealth_like_buff_t( rogue_t* r, util::string_view name, const spell_data_t* spell ) :
    BuffBase( r, name, spell ), rogue( r )
  {
  }

  void execute( int stacks, double value, timespan_t duration ) override
  {
    bb::execute( stacks, value, duration );

    if ( rogue->stealthed( STEALTH_BASIC | STEALTH_SHADOW_DANCE ) )
    {
      if ( rogue->talent.assassination.improved_garrote->ok() )
        rogue->buffs.improved_garrote_aura->trigger();

      if ( rogue->talent.subtlety.premeditation->ok() )
        rogue->buffs.premeditation->trigger();

      if ( rogue->talent.subtlety.silent_storm->ok() )
        rogue->buffs.silent_storm->trigger();

      if ( rogue->talent.subtlety.shadow_focus->ok() )
        rogue->buffs.shadow_focus->trigger();
    }

    if ( rogue->stealthed( STEALTH_VANISH | STEALTH_SHADOW_DANCE ) )
    {
      if ( rogue->talent.subtlety.shot_in_the_dark->ok() )
        rogue->buffs.shot_in_the_dark->trigger();
    }

    if ( rogue->legendary.master_assassins_mark && rogue->stealthed( STEALTH_BASIC ) )
      rogue->buffs.master_assassins_mark_aura->trigger();
  }

  void expire_override( int expiration_stacks, timespan_t remaining_duration ) override
  {
    bb::expire_override( expiration_stacks, remaining_duration );

    // Don't swap these buffs around if we are still in stealth due to Vanish expiring
    if ( !rogue->stealthed( STEALTH_BASIC ) )
    {
      rogue->buffs.improved_garrote_aura->expire();
      rogue->buffs.master_assassins_mark_aura->expire();

      // 2023-10-21 -- Premeditation does not persist into Subterfuge when Stealth expires
      if ( rogue->bugs )
      {
        rogue->buffs.premeditation->expire();
      }
    }

    if ( !rogue->stealthed( STEALTH_BASIC | STEALTH_SHADOW_DANCE ) )
    {
      rogue->buffs.shadow_focus->expire();
    }
  }

private:
  using bb = BuffBase;
};

// Note, stealth buff is set a max time of half the nominal fight duration, so it can be
// forced to show in sample sequence tables.
struct stealth_t : public stealth_like_buff_t<buff_t>
{
  stealth_t( rogue_t* r ) :
    base_t( r, "stealth", r->spell.stealth )
  {
    set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT );
    set_duration( sim->max_time / 2 );
  }

  void execute( int stacks, double value, timespan_t duration ) override
  {
    base_t::execute( stacks, value, duration );
    rogue->cancel_auto_attacks();

    // Activating stealth buff (via expiring Vanish) also removes Shadow Dance. Not an issue in general since Stealth cannot be used during Dance.
    rogue->buffs.shadow_dance->expire();
  }
};

// Vanish now acts like "stealth like abilities".
struct vanish_t : public stealth_like_buff_t<buff_t>
{
  std::vector<cooldown_t*> shadowdust_cooldowns;
  const timespan_t shadowdust_reduction;

  vanish_t( rogue_t* r ) :
    base_t( r, "vanish", r->spell.vanish_buff ),
    shadowdust_reduction( timespan_t::from_seconds( r->find_spell( 340080 )->effectN( 1 ).base_value() ) )
  {
    if ( r->legendary.invigorating_shadowdust )
    {
      shadowdust_cooldowns = {
        r->cooldowns.adrenaline_rush, r->cooldowns.between_the_eyes, r->cooldowns.blade_flurry,
        r->cooldowns.blade_rush, r->cooldowns.blind, r->cooldowns.cloak_of_shadows,
        r->cooldowns.deathmark, r->cooldowns.evasion, r->cooldowns.feint, r->cooldowns.garrote,
        r->cooldowns.goremaws_bite, r->cooldowns.gouge, r->cooldowns.grappling_hook,
        r->cooldowns.keep_it_rolling, r->cooldowns.killing_spree, r->cooldowns.kingsbane,
        r->cooldowns.roll_the_bones, r->cooldowns.secret_technique, r->cooldowns.shadow_blades,
        r->cooldowns.shadow_dance, r->cooldowns.shadowstep, r->cooldowns.shiv, r->cooldowns.sprint,
        r->cooldowns.thistle_tea,
        // Audit 4 (11 Nov 2026): Shadowlands' list held the covenant abilities too (Sepsis, Flagellation, Serrated
        // Bone Spike, Echoing Reprimand); this port builds them as actions, so their cooldowns are found by name.
        r->get_cooldown( "sepsis" ), r->get_cooldown( "flagellation" ), r->get_cooldown( "serrated_bone_spike" ),
        r->get_cooldown( "echoing_reprimand" )
      };
    }
  }

  void execute( int stacks, double value, timespan_t duration ) override
  {
    base_t::execute( stacks, value, duration );
    rogue->cancel_auto_attacks();

    if ( rogue->legendary.invigorating_shadowdust )
    {
      for ( cooldown_t* cooldown : shadowdust_cooldowns )
      {
        if ( cooldown && cooldown->down() )
          cooldown->adjust( -shadowdust_reduction, false );
      }
      rogue->procs.invigorating_shadowdust->occur();
    }

    // Vanish drops combat if in combat with non-bosses, relevant for some trinket effects
    if ( !rogue->in_boss_encounter )
      rogue->leave_combat();
  }

  void expire_override( int expiration_stacks, timespan_t remaining_duration ) override
  {
    // Stealth proc if Vanish fully ends (i.e. isn't broken before the expiration)
    if ( remaining_duration == timespan_t::zero() )
    {
      rogue->buffs.stealth->trigger();
    }

    base_t::expire_override( expiration_stacks, remaining_duration );
  }
};

// Shadow dance acts like "stealth like abilities"
struct shadow_dance_t : public stealth_like_buff_t<buff_t>
{
  shadow_dance_t( rogue_t* p ) :
    base_t( p, "shadow_dance", p->spec.shadow_dance )
  {
    set_cooldown( timespan_t::zero() );
  }

  timespan_t buff_duration() const override
  {
    timespan_t bd = stealth_like_buff_t::buff_duration();

    if ( rogue->buffs.the_first_dance->up() )
    {
      bd += rogue->spec.the_first_dance_buff->effectN( 1 ).time_value();
    }

    // Current testing is that this applies the rating tooltip percentage value after TfD
    if ( rogue->talent.subtlety.deepening_shadows->ok() )
    {
      double h = std::max( 0.0, rogue->composite_melee_haste_rating() ) / rogue->current.rating.attack_haste;
      // 2026-04-08 -- Currently doesn't appear to use diminishing returns
      if ( !rogue->bugs )
      {
        h = rogue->apply_combat_rating_dr( RATING_MELEE_HASTE, h );
      }
      bd *= 1.0 + rogue->spec.deepening_shadows_buff->effectN( 3 ).percent() * h;
    }

    return bd;
  }

  void execute( int stacks, double value, timespan_t duration ) override
  {
    stealth_like_buff_t::execute( stacks, value, duration );

    if ( rogue->talent.subtlety.danse_macabre->ok() )
    {
      rogue->danse_macabre_tracker.clear();
    }

    rogue->buffs.the_first_dance->expire();
  }

  void expire_override( int expiration_stacks, timespan_t remaining_duration ) override
  {
    stealth_like_buff_t::expire_override( expiration_stacks, remaining_duration );

    if ( rogue->talent.subtlety.lingering_shadow->ok() )
    {
      rogue->buffs.lingering_shadow->cancel();
      rogue->buffs.lingering_shadow->trigger( rogue->buffs.lingering_shadow->max_stack() );
    }

    if ( rogue->talent.subtlety.danse_macabre->ok() )
    {
      rogue->danse_macabre_tracker.clear();
    }

    // These buffs do not persist after Shadow Dance expires, unlike normal Stealth
    rogue->buffs.improved_garrote->expire();
  }

  void update_duration()
  {
    if ( !check() || !rogue->talent.subtlety.deepening_shadows->ok() )
      return;

    // When haste changes during the buff uptime, it extends if greater than the original duration
    timespan_t trigger_duration = elapsed( sim->current_time() ) + remains();
    timespan_t new_duration = buff_duration();
    if ( new_duration > trigger_duration )
    {
      timespan_t extra_duration = new_duration - trigger_duration;
      sim->print_log( "{} {} extends original duration from {} to {} ({})", *rogue, *this,
                      trigger_duration.total_seconds(), new_duration.total_seconds(), extra_duration.total_seconds() );
      extend_duration( extra_duration );
    }
  }
};

struct slice_and_dice_t : public rogue_buff_t
{
  struct recuperator_t : public actions::rogue_heal_t
  {
    recuperator_t( util::string_view name, rogue_t* p ) :
      rogue_heal_t( name, p, p->spell.recuperator_heal )
    {
      // This is treated as direct triggered by the tick callback on SnD to avoid duration/refresh desync
      direct_tick = not_a_proc = true;
      may_crit = false;
      dot_duration = timespan_t::zero();
      base_pct_heal = p->talent.rogue.recuperator->effectN( 1 ).percent();

      // BracketSim legacy compatibility: the conduit Recuperator (231) adds to
      // the talent's share rather than replacing it.
      base_pct_heal += p->legacy_conduits.percent( 231 );
      base_dd_min = base_dd_max = 1; // HAX: Make it always heal as this procs things in-game even with 0 value
    }

    result_amount_type amount_type( const action_state_t*, bool ) const override
    { return result_amount_type::HEAL_OVER_TIME; }
  };

  rogue_t* rogue;
  recuperator_t* recuperator;

  slice_and_dice_t( rogue_t* p ) :
    rogue_buff_t( p, "slice_and_dice", p->spell.slice_and_dice ),
    rogue( p ),
    recuperator( nullptr )
  {
    set_default_value_from_effect_type( A_MOD_RANGED_AND_MELEE_AUTO_ATTACK_SPEED );
    set_refresh_behavior( buff_refresh_behavior::PANDEMIC );
    add_invalidate( CACHE_AUTO_ATTACK_SPEED );
    set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT );

    if ( p->talent.rogue.recuperator->ok() || p->legendary.celerity ||
         p->legacy_conduits.has( 231 ) )
    {
      set_period( p->find_spell( 426605 )->effectN( 1 ).period() );
    }

    // BracketSim legacy compatibility: the conduit Recuperator (231) heals off
    // the same tick as the modern talent of the same name, and works without
    // it - so the action must be BUILT when either is present or the tick
    // callback below has nothing to call.
    if ( p->talent.rogue.recuperator->ok() || p->legacy_conduits.has( 231 ) )
    {
      recuperator = p->get_background_action<recuperator_t>( "recuperator" );
    }

    set_tick_callback( [ this ]( buff_t*, int, timespan_t ) {
      if ( rogue->legendary.celerity && rogue->specialization() == ROGUE_OUTLAW &&
           rng().roll( rogue->find_spell( 340087 )->effectN( 2 ).percent() ) )
      {
        const timespan_t duration = timespan_t::from_seconds(
          rogue->find_spell( 340087 )->effectN( 3 ).base_value() );
        rogue->buffs.adrenaline_rush->extend_duration_or_trigger( duration );
      }

      if ( recuperator )
      {
        recuperator->set_target( rogue );
        recuperator->execute();
      }
    } );
  }
};

struct rogue_poison_buff_t : public buff_t
{
  rogue_poison_buff_t( rogue_td_t& r, util::string_view name, const spell_data_t* spell ) :
    buff_t( r, name, spell )
  { }
};

struct wound_poison_t : public rogue_poison_buff_t
{
  wound_poison_t( rogue_td_t& r ) :
    rogue_poison_buff_t( r, "wound_poison", debug_cast<rogue_t*>( r.source )->spell.wound_poison->effectN( 1 ).trigger() )
  {
  }
};

struct atrophic_poison_t : public rogue_poison_buff_t
{
  atrophic_poison_t( rogue_td_t& r ) :
    rogue_poison_buff_t( r, "atrophic_poison", debug_cast<rogue_t*>( r.source )->talent.rogue.atrophic_poison->effectN( 1 ).trigger() )
  {
  }
};

struct crippling_poison_t : public rogue_poison_buff_t
{
  crippling_poison_t( rogue_td_t& r ) :
    rogue_poison_buff_t( r, "crippling_poison", debug_cast<rogue_t*>( r.source )->spell.crippling_poison->effectN( 1 ).trigger() )
  { }
};

struct numbing_poison_t : public rogue_poison_buff_t
{
  numbing_poison_t( rogue_td_t& r ) :
    rogue_poison_buff_t( r, "numbing_poison", debug_cast<rogue_t*>( r.source )->talent.rogue.numbing_poison->effectN( 1 ).trigger() )
  { }
};

struct roll_the_bones_t : public buff_t
{
  rogue_t* rogue;
  std::array<buff_t*, 4> buffs;
  std::array<proc_t*, 4> procs;
  std::array<proc_t*, 4> loss_procs;

  roll_the_bones_t( rogue_t* r ) :
    buff_t( r, "roll_the_bones", r->spec.roll_the_bones ),
    rogue( r )
  {
    set_cooldown( timespan_t::zero() );

    buffs = {
      rogue->buffs.one_of_a_kind,
      rogue->buffs.double_trouble,
      rogue->buffs.triple_threat,
      rogue->buffs.jackpot
    };
  }

  void extend_secondary_buffs( timespan_t duration )
  {
    for ( auto buff : buffs )
    {
      // 2022-12-12 -- Keep it Rolling does not appear to be able to extend buffs past 60s
      auto extend_duration = rogue->bugs ?
        std::max( 0_s, std::min( duration, ( 60_s - buff->remains() ) ) ) :
        duration;

      buff->extend_duration( extend_duration );
    }
  }

  void expire_secondary_buffs()
  {
    for ( std::size_t i = 0; i < buffs.size(); i++ )
    {
      if ( buffs[ i ]->check() )
      {
        loss_procs[ i ]->occur();
        buffs[ i ]->expire();
      }
    }
  }

  // BracketSim legacy compatibility: Count the Odds (conduit 244) hands out a
  // single spare Roll the Bones buff for a few seconds. Shadowlands rolled
  // from six and Midnight has four, so this picks at random from whichever of
  // the four are not already running - the same rule against a smaller set.
  // A roll with nothing left to give is recorded rather than silently dropped.
  void legacy_count_the_odds_trigger( timespan_t duration )
  {
    if ( !rogue->legacy_conduits.has( 244 ) )
      return;

    std::vector<buff_t*> inactive_buffs;
    for ( buff_t* buff : buffs )
    {
      if ( !buff->check() )
        inactive_buffs.push_back( buff );
    }

    if ( inactive_buffs.empty() )
    {
      rogue->procs.legacy_count_the_odds_capped->occur();
      return;
    }

    unsigned idx = static_cast<unsigned>( rng().range( 0, as<double>( inactive_buffs.size() ) ) );
    inactive_buffs[ idx ]->trigger( duration );
    rogue->procs.legacy_count_the_odds->occur();
  }

  unsigned random_roll( bool loaded_dice )
  {
    unsigned num_buffs = 0;

    if ( rogue->options.fixed_rtb_odds.empty() )
    {
      // RtB uses hardcoded probabilities even after the redesign
      // Mass log analysis suggests 56% / 28% / 12% / 4% baseline
      rogue->options.fixed_rtb_odds = { 56.0, 28.0, 12.0, 4.0 };

      // Sleight of Hand appears to increase the odds of 2/3/4 rolls by the value
      // (multiplicative) and decreases 1 roll according to the new total
      if ( rogue->talent.outlaw.sleight_of_hand->ok() )
      {
        const double bonus = rogue->talent.outlaw.sleight_of_hand->effectN( 1 ).percent();

        for ( int i : { 1, 2, 3 } )
        {
          const double shift = rogue->options.fixed_rtb_odds[ i ] * bonus;
          rogue->options.fixed_rtb_odds[ i ] += shift;
          rogue->options.fixed_rtb_odds[ 0 ] -= shift;
        }
      }

      // BracketSim legacy compatibility: the conduit Sleight of Hand (243)
      // moves probability off the single-buff roll and onto the two-buff one.
      // value(), not percent() - the odds table is written in whole percentage
      // points, so the raw twenty is what belongs here.
      if ( rogue->legacy_conduits.has( 243 ) )
      {
        double shift = rogue->legacy_conduits.value( 243 );
        rogue->options.fixed_rtb_odds[ 0 ] -= shift;
        rogue->options.fixed_rtb_odds[ 1 ] += shift;
      }

      rogue->sim->print_log( "{} {} odds set to {:.1f}% / {:.1f}% / {:.1f}% / {:.1f}% buffs",
                             *rogue, *this, rogue->options.fixed_rtb_odds[ 0 ], rogue->options.fixed_rtb_odds[ 1 ],
                             rogue->options.fixed_rtb_odds[ 2 ], rogue->options.fixed_rtb_odds[ 3 ] );
    }

    if ( !rogue->options.fixed_rtb_odds.empty() )
    {
      std::vector<double> current_odds = rogue->options.fixed_rtb_odds;

      double odd_sum = 0.0;
      for ( const double& chance : current_odds )
        odd_sum += chance;
      double roll = rng().range( 0.0, odd_sum );
      
      double aggregate = 0.0;
      for ( const double& chance : current_odds )
      {
        aggregate += chance;
        num_buffs++;
        if ( roll < aggregate )
        {
          break;
        }
      }

      // Loaded Dice always elevates the rolled state by 1
      if ( loaded_dice )
      {
        num_buffs += 1;
      }

      // PTR TOCHECK: Better Lucky Than Good is checked after Loaded Dice
      if ( rogue->is_ptr() && rogue->talent.outlaw.better_lucky_than_good->ok() && num_buffs == 1 )
      {
        num_buffs += 1;
      }
    }

    num_buffs = std::clamp( num_buffs, 1U, 4U );

    return num_buffs;
  }

  unsigned roll_the_bones( timespan_t duration )
  {
    unsigned rolled;
   
    if ( rogue->options.fixed_rtb > 0 )
    {
      rolled = rogue->options.fixed_rtb;
    }
    else
    {
      rolled = random_roll( rogue->buffs.loaded_dice->up() );
    }

    assert( rolled > 0 && rolled <= buffs.size() );

    buffs[ rolled - 1 ]->trigger( duration );
    return rolled;
  }

  void execute( int stacks, double value, timespan_t duration ) override
  {
    // BracketSim legacy (25 Nov 2026 audit #54): Count the Odds - a buff with more time left than the current roll is
    // kept through the new roll (9.2.7 sc_rogue.cpp:5770-5805 count_the_odds_states).
    std::vector<std::pair<buff_t*, timespan_t>> keep;
    if ( rogue->legacy_conduits.has( 244 ) )
    {
      const timespan_t old_remains = remains();
      for ( buff_t* b : buffs )
        if ( b->check() && b->remains() > old_remains )
          keep.emplace_back( b, b->remains() );
    }

    buff_t::execute( stacks, value, duration );

    const timespan_t roll_duration = remains();

    expire_secondary_buffs();

    const unsigned buffs_rolled = roll_the_bones( roll_duration );

    for ( auto& k : keep )
      if ( !k.first->check() )
        k.first->trigger( k.second );

    procs[ buffs_rolled - 1 ]->occur();
    rogue->buffs.loaded_dice->expire();

    current_value = buffs_rolled; // Store in the container buff
  }
};

} // end namespace buffs

// ==========================================================================
// Rogue Triggers
// ==========================================================================

void rogue_t::trigger_venomous_wounds_death( player_t* target )
{
  // Don't pollute results at the end-of-iteration deaths of everyone
  if ( sim->event_mgr.canceled )
  {
    return;
  }

  if ( !talent.assassination.venomous_wounds->ok() )
    return;

  rogue_td_t* td = get_target_data( target );
  if ( !td->is_poisoned() )
    return;

  // No end event means it naturally expired
  if ( !td->dots.rupture->is_ticking() || td->dots.rupture->remains() == timespan_t::zero() )
  {
    return;
  }

  // TODO: Exact formula?
  unsigned full_ticks_remaining =
      (unsigned)( td->dots.rupture->remains() / td->dots.rupture->current_action->base_tick_time );

  // MIDNIGHT TOCHECK -- Assume this was revised with the new tick values based on patch notes, maybe reduced more
  double poisoned_bleeds = 0;
  for ( auto t : sim->target_non_sleeping_list )
  {
    rogue_td_t* tdata = get_target_data( t );
    if ( tdata->is_poisoned() )
    {
      poisoned_bleeds += tdata->dots.garrote->is_ticking() + tdata->dots.rupture->is_ticking();
    }
  }

  // 2026-03-24 -- Logs indicate the descripted formula is closer to #bleeds / 2 rather than #bleeds
  const double refund_amount = poisoned_bleeds <= 2 ?
    talent.assassination.venomous_wounds->effectN( 1 ).base_value() :
    talent.assassination.venomous_wounds->effectN( 1 ).base_value() /
    std::pow( poisoned_bleeds / 2.0, talent.assassination.venomous_wounds->effectN( 3 ).percent() );

  sim->print_log( "{} venomous_wounds replenish on death: full_ticks={}, ticks_left={}, vw_replenish={}, remaining_time={}",
                  *this, full_ticks_remaining, td->dots.rupture->ticks_left(), refund_amount, td->dots.rupture->remains() );

  resource_gain( RESOURCE_ENERGY, full_ticks_remaining * refund_amount, gains.venomous_wounds_death,
                 td->dots.rupture->current_action );
}

[[maybe_unused]] void rogue_t::do_exsanguinate( dot_t* dot, double rate )
{
  if ( !dot->is_ticking() )
    return;

  auto rs = actions::rogue_attack_t::cast_state( dot->state );
  const double new_rate = rs->get_exsanguinated_rate() * rate;
  const double coeff = 1.0 / rate;

  sim->print_log( "{} exsanguinates {} tick rate by {:.1f} from {:.1f} to {:.1f}",
                  *this, *dot, rate, rs->get_exsanguinated_rate(), new_rate );

  // Since the advent of hasted bleed exsanguinate works differently though.
  // Note: PTR testing shows Exsanguinated compound multiplicatively (2x -> 4x -> 8x -> etc.)
  rs->set_exsanguinated_rate( new_rate );
  dot->adjust_full_ticks( coeff );
}

template <typename Base>
void actions::rogue_action_t<Base>::spend_combo_points( const action_state_t* state )
{
  if ( !consumes_combo_points() )
    return;

  if ( !ab::hit_any_target )
    return;

  [[maybe_unused]] const auto rs = cast_state( state );
  double max_spend = std::min( p()->current_cp(), p()->consume_cp_max() );
  double cp_loss = max_spend;

  if ( affected_by.mid2_outlaw_4pc && p()->buffs.mid2_outlaw_4pc->check() )
    cp_loss = 0;

  ab::stats->consume_resource( RESOURCE_COMBO_POINT, max_spend );
  p()->resource_loss( RESOURCE_COMBO_POINT, cp_loss );
  if ( p()->bracketsim_exploit_weakness && max_spend > 0 && p()->rng().roll( std::min( 1.0, 0.2 * max_spend ) ) )
    p()->bracketsim_exploit_weakness->trigger();

  p()->sim->print_log( "{} consumes {} {} for {} ({})", *p(), cp_loss, util::resource_type_string( RESOURCE_COMBO_POINT ),
                       *this, p()->current_cp() );
  // Remove Supercharger Buffs
  consume_supercharger( state );

  // BracketSim legacy compatibility: Flagellation lashes once per combo point
  // spent, and each lash is worth another stack of its haste buff.
  if ( p()->buffs.legacy_flagellation->check() && p()->active.legacy_flagellation_lash )
  {
    for ( int i = 0; i < as<int>( max_spend ); i++ )
    {
      p()->buffs.legacy_flagellation->bump();
      p()->active.legacy_flagellation_lash->execute_on_target( state->target );
    }

    // BracketSim legacy compatibility: Obedience shortens Flagellation's own
    // cooldown by effect 1 for every combo point spent into it.
    if ( p()->legendary.obedience && p()->cooldowns.legacy_flagellation )
    {
      p()->cooldowns.legacy_flagellation->adjust(
          -timespan_t::from_millis( p()->find_spell( 354703 )->effectN( 1 ).base_value() ) * max_spend );
    }
  }

  // Legacy Azerite: Replicating Shadows. One roll per Combo Point spent to
  // splash the finisher's damage and copy Rupture to a nearby target.
  if ( p()->active.legacy_replicating_shadows &&
       ab::rng().roll( max_spend * p()->azerite.replicating_shadows.spell_ref().effectN( 2 ).percent() ) )
  {
    p()->active.legacy_replicating_shadows->execute_on_target( state->target );
  }

  if ( p()->talent.outlaw.deadly_pursuit->ok() )
  {
    if ( p()->buffs.deadly_pursuit_cdr->check() )
      p()->buffs.deadly_pursuit_cdr->expire();
    else if ( p()->buffs.deadly_pursuit->check() )
      p()->buffs.deadly_pursuit->refresh();
    else
    {
      // 2026-06-30 -- PTR TOCHECK: MID2 Outlaw 4pc does not contribute towards Deadly Pursuit
      if ( cp_loss > 0 )
        p()->buffs.deadly_pursuit_tracker->trigger( as<int>( cp_loss ) );
    }
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_auto_attack( const action_state_t* /* state */ )
{
  if ( !p()->main_hand_attack || p()->main_hand_attack->execute_event || !p()->off_hand_attack || p()->off_hand_attack->execute_event )
    return;

  if ( !ab::data().flags( spell_attribute::SX_MELEE_COMBAT_START ) )
    return;

  p()->auto_attack->execute();
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_combo_point_gain( int cp, gain_t* gain )
{
  p()->resource_gain( RESOURCE_COMBO_POINT, cp, gain, this );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_energy_refund()
{
  double energy_restored = ab::last_resource_cost * 0.80;
  p()->resource_gain( RESOURCE_ENERGY, energy_restored, p()->gains.energy_refund );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_poisons( const action_state_t* state )
{
  if ( !ab::result_is_hit( state->result ) )
    return;

  auto trigger_lethal_poison = [this, state]( rogue_poison_t* poison ) {
    if ( poison )
    {
      // 2021-06-29 -- For reasons unknown, Deadly Poison has its own proc logic
      bool procs_lethal_poison = p()->specialization() == ROGUE_ASSASSINATION &&
        poison->data().id() == p()->talent.assassination.deadly_poison->id() ?
        procs_deadly_poison() : procs_poison();

      if ( procs_lethal_poison )
        poison->trigger( state );
    }
  };

  // BracketSim (12 Oct 2026): the hand whose hit applies the poison, for weapon procs that roll on poison hits.
  p()->bracketsim.poison_source_weapon = state->action ? state->action->weapon : nullptr;
  trigger_lethal_poison( p()->active.lethal_poison );
  trigger_lethal_poison( p()->active.lethal_poison_dtb );

  if ( procs_poison() )
  {
    if ( p()->active.nonlethal_poison )
      p()->active.nonlethal_poison->trigger( state );

    if ( p()->active.nonlethal_poison_dtb )
      p()->active.nonlethal_poison_dtb->trigger( state );
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_seal_fate( const action_state_t* state )
{
  if ( !p()->talent.assassination.seal_fate->ok() )
    return;

  if ( !procs_seal_fate() )
    return;

  if ( state->result != RESULT_CRIT )
    return;

  if ( !p()->rng().roll( p()->talent.assassination.seal_fate->effectN( 1 ).percent() ) )
    return;

  trigger_combo_point_gain( as<int>( p()->talent.assassination.seal_fate->effectN( 2 ).trigger()->effectN( 1 ).base_value() ),
                            p()->gains.seal_fate );

  if ( p()->talent.fatebound.deal_fate->ok() && procs_deal_fate() )
  {
    if ( !p()->rng().roll( p()->talent.fatebound.deal_fate->effectN( 1 ).percent() ) )
      return;

    trigger_combo_point_gain( as<int>( p()->spell.deal_fate_energize->effectN( 1 ).base_value() ), p()->gains.deal_fate );
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_main_gauche( const action_state_t* state )
{
  if ( !p()->mastery.main_gauche->ok() )
    return;

  if ( !ab::has_amount_result() )
    return;

  if ( !ab::result_is_hit( state->result ) )
    return;

  if ( !procs_main_gauche() )
    return;

  double proc_chance = p()->mastery.main_gauche->proc_chance();

  if ( p()->buffs.blade_flurry->check() )
  {
    proc_chance += p()->spec.blade_flurry->effectN( 5 ).percent();

    // BracketSim legacy compatibility: the conduit Ambidexterity (242) adds to
    // Main Gauche's chance, but only while Blade Flurry is up - which is why it
    // sits inside this block rather than beside it.
    proc_chance += p()->legacy_conduits.percent( 242 );
  }

  if ( !p()->rng().roll( proc_chance ) )
    return;

  p()->active.main_gauche->trigger_secondary_action( state->target );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_fatal_flourish( const action_state_t* state )
{
  if ( !p()->talent.outlaw.fatal_flourish->ok() || !ab::result_is_hit( state->result ) || !procs_fatal_flourish() )
    return;

  double chance = p()->talent.outlaw.fatal_flourish->effectN( 1 ).percent();
  if ( state->action != p()->active.main_gauche && state->action->weapon )
    chance *= state->action->weapon->swing_time.total_seconds() / 2.6;
  if ( !p()->rng().roll( chance ) )
    return;

  double gain = p()->talent.outlaw.fatal_flourish->effectN( 1 ).trigger()->effectN( 1 ).resource( RESOURCE_ENERGY );

  p()->resource_gain( RESOURCE_ENERGY, gain, p()->gains.fatal_flourish, state->action );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_doomblade( const action_state_t* state )
{
  if ( !ab::result_is_hit( state->result ) || !p()->active.doomblade )
    return;

  // BracketSim legacy compatibility: the Doomblade runeforge (spell 340082) and
  // the modern Assassination talent do the same thing - a share of the Mutilate
  // strike left on the target as a bleed - so whichever is present supplies the
  // share. The talent wins when both are somehow set, which cannot happen in
  // game and only matters for a probe.
  //
  // The runeforge flag was DETECTED AND NEVER READ, and the talent of the same
  // name being fully implemented is exactly why it read as ported.
  double pct = 0.0;
  if ( p()->talent.assassination.doomblade->ok() )
    pct = p()->talent.assassination.doomblade->effectN( 1 ).percent();
  else if ( p()->legendary.doomblade )
    pct = p()->find_spell( 340082 )->effectN( 1 ).percent();

  if ( pct <= 0.0 )
    return;

  const double dot_damage = state->result_amount * pct;
  residual_action::trigger( p()->active.doomblade, state->target, dot_damage );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_poison_bomb( const action_state_t* state )
{
  if ( !p()->talent.assassination.poison_bomb->ok() || !ab::result_is_hit( state->result ) )
    return;

  // They put 25 as value in spell data and divide it by 10 later, it's due to the int restriction.
  const auto rs = cast_state( state );
  if ( p()->rng().roll( p()->talent.assassination.poison_bomb->effectN( 1 ).percent() / 10 * rs->get_combo_points() ) )
  {
    make_event<ground_aoe_event_t>( *p()->sim, p(), ground_aoe_params_t()
      .target( state->target )
      .pulse_time( p()->spec.poison_bomb_driver->duration() / p()->talent.assassination.poison_bomb->effectN( 2 ).base_value() )
      .duration( p()->spec.poison_bomb_driver->duration() )
      .action( p()->active.poison_bomb ) );
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_venomous_wounds( const action_state_t* state )
{
  if ( !p()->talent.assassination.venomous_wounds->ok() )
    return;

  if ( !p()->get_target_data( state->target )->is_poisoned() )
    return;

  if ( !ab::result_is_hit( state->result ) )
    return;

  double chance = p()->talent.assassination.venomous_wounds->proc_chance();
  if ( !p()->rng().roll( chance ) )
    return;

  double poisoned_bleeds = 0;
  for ( auto t : ab::sim->target_non_sleeping_list )
  {
    rogue_td_t* tdata = p()->get_target_data( t );
    if ( tdata->is_poisoned() && ab::get_dot( t )->is_ticking() )
    {
      poisoned_bleeds++;
    }
  }

  const double refund_amount = p()->talent.assassination.venomous_wounds->effectN( 1 ).base_value() /
    std::pow( poisoned_bleeds, p()->talent.assassination.venomous_wounds->effectN( 3 ).percent() );

  p()->venomous_wounds_accumulator += refund_amount;
  p()->sim->print_debug( "{} {} accumulates {} Venomous Wounds ({})", *p(), *this, refund_amount, p()->venomous_wounds_accumulator );

  const int energize = as<int>( std::floor( p()->venomous_wounds_accumulator ) );
  if ( energize >= 1 )
  {
    p()->resource_gain( RESOURCE_ENERGY, energize, p()->gains.venomous_wounds );
    p()->venomous_wounds_accumulator -= energize;
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_blade_flurry( const action_state_t* state )
{
  if ( !procs_blade_flurry() )
    return;

  if ( state->result_total <= 0 )
    return;

  if ( !p()->buffs.blade_flurry->check() )
    return;

  if ( !ab::result_is_hit( state->result ) )
    return;

  if ( p()->sim->active_enemies == 1 )
    return;

  // Compute Blade Flurry modifier
  double multiplier = p()->buffs.blade_flurry->check_value();

  // 2024-08-12 -- This effect is whitelisted damage modifer in the Flawless Form buff
  if ( p()->talent.trickster.nimble_flurry->ok() && p()->buffs.flawless_form->check() )
  {
    multiplier *= 1.0 + p()->spell.flawless_form_buff->effectN( 3 ).percent();
  }

  if ( p()->is_ptr() && p()->talent.outlaw.precise_cuts->ok() )
  {
    const auto num_targets = as<int>( p()->active.blade_flurry->targets_in_range_list( p()->active.blade_flurry->target_list() ).size() );
    // Active Blade Flurry considers the main target towards Precise Cuts
    if ( num_targets < p()->talent.outlaw.precise_cuts->effectN( 2 ).base_value() )
    {
      multiplier *= 1.0 + p()->talent.outlaw.precise_cuts->effectN( 1 ).percent();
    }
  }

  p()->active.blade_flurry->trigger_residual_action( state, multiplier, !p()->is_ptr(), !p()->is_ptr() );

  // Legacy Azerite: Keep Your Wits About You - "When an attack Blade Flurries, increase the chance for
  // Sinister Strike to strike again" (12 Nov 2026: the buff was never triggered).
  if ( p()->azerite.keep_your_wits_about_you.ok() )
    p()->buffs.keep_your_wits_about_you->trigger();
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_ruthlessness_cp( const action_state_t* state )
{
  if ( !p()->talent.outlaw.ruthlessness->ok() || !affected_by.ruthlessness || is_secondary_action() )
    return;

  if ( !ab::result_is_hit( state->result ) )
    return;

  int cp = cast_state( state )->get_combo_points();
  
  // 2026-06-29 -- PTR TOCHECK: MID2 Outlaw 4pc can only trigger Ruthlessness if its effective CPs are
  //               boosted by Supercharger or Coup de Grace
  if ( p()->bugs && affected_by.mid2_outlaw_4pc && p()->buffs.mid2_outlaw_4pc->check() )
    cp = std::max( 0, cp - as<int>( p()->consume_cp_max() ) );

  if ( cp == 0 )
    return;

  int cp_gain = 0;

  if ( !p()->is_ptr() )
  {
    double cp_chance = p()->talent.outlaw.ruthlessness->effectN( 1 ).pp_combo_points() * cp / 100.0;
    
    if ( cp_chance > 1 )
    {
      cp_gain += 1;
      cp_chance -= 1;
    }

    if ( p()->rng().roll( cp_chance ) )
    {
      cp_gain += 1;
    }
  }
  else
  {
    if ( cp >= as<int>( p()->talent.outlaw.ruthlessness->effectN( 1 ).base_value() ) )
    {
      cp_gain += 1;

      if ( p()->rng().roll( p()->talent.outlaw.ruthlessness->effectN( 2 ).percent() ) )
        cp_gain += 1;
    }
  }

  if ( cp_gain > 0 )
  {
    // TOCHECK -- Technically triggers spell 139546
    trigger_combo_point_gain( cp_gain, p()->gains.ruthlessness );
  }
}

// BracketSim legacy compatibility: Count the Odds (conduit 244).
template <typename Base>
void actions::rogue_action_t<Base>::trigger_legacy_count_the_odds( const action_state_t* state )
{
  if ( !ab::result_is_hit( state->result ) || !p()->legacy_conduits.has( 244 ) )
    return;

  // Effect 3 is a whole-percent bonus applied to BOTH the chance and the
  // duration while stealthed; effect 2 is the base duration in seconds. Both
  // sit on the conduit's own spell, which Midnight ships.
  const spell_data_t* cd = p()->find_spell( 341546 );
  const double stealth_bonus =
      p()->stealthed( STEALTH_BASIC | STEALTH_SHADOWMELD ) ? 1.0 + cd->effectN( 3 ).percent() : 1.0;

  if ( !p()->rng().roll( p()->legacy_conduits.percent( 244 ) * stealth_bonus ) )
    return;

  const timespan_t duration =
      timespan_t::from_seconds( cd->effectN( 2 ).base_value() ) * stealth_bonus;
  debug_cast<buffs::roll_the_bones_t*>( p()->buffs.roll_the_bones )
      ->legacy_count_the_odds_trigger( duration );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_shadow_techniques( const action_state_t* state )
{
  if ( !p()->spec.shadow_techniques->ok() || !ab::result_is_hit( state->result ) )
    return;

  p()->sim->print_debug( "{} trigger_shadow_techniques increment from {} to {}", *p(), p()->shadow_techniques_counter, p()->shadow_techniques_counter + 1 );

  const unsigned shadowcraft_adjustment = ( p()->talent.subtlety.shadowcraft->ok() && p()->buffs.shadow_dance->check() ) ? 1 : 0;
  const unsigned shadow_techniques_upper = 3 - shadowcraft_adjustment;
  const unsigned shadow_techniques_lower = 2;
  if ( ++p()->shadow_techniques_counter >= shadow_techniques_upper ||
       ( p()->shadow_techniques_counter == shadow_techniques_lower && p()->rng().roll( 0.5 ) ) )
  {
    // Trigger ICD only appears to be enforced on AA triggers, not Apex-triggered stacks
    if ( p()->cooldowns.shadow_techniques_icd->down() )
    {
      p()->sim->print_debug( "{} trigger_shadow_techniques from {} skipped due to internal cooldown ({} remains)",
                             *p(), *this, p()->cooldowns.shadow_techniques_icd->remains() );
      return;
    }

    trigger_shadow_techniques_buff( state );
    p()->sim->print_debug( "{} trigger_shadow_techniques proc'd at {}, resetting counter to 0", *p(), p()->shadow_techniques_counter );

    // BracketSim legacy compatibility: Stiletto Staccato (conduit 247) pulls
    // Shadow Blades forward on every Shadow Techniques proc. The rank table
    // holds the value in SECONDS, which is why this reads value() rather than
    // the millisecond-shaped time_value() the cooldown conduits use.
    if ( p()->legacy_conduits.has( 247 ) )
      p()->cooldowns.shadow_blades->adjust(
          -timespan_t::from_seconds( p()->legacy_conduits.value( 247 ) ), true );

    p()->shadow_techniques_counter = 0;
    p()->cooldowns.shadow_techniques_icd->start();
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_shadow_techniques_buff( const action_state_t* state, bool ignore_shadowcraft )
{
  if ( !p()->spec.shadow_techniques->ok() )
    return;

  const double energy_gain = p()->spec.shadow_techniques_energize->effectN( 2 ).base_value();
  const unsigned shadowcraft_adjustment = ( p()->talent.subtlety.shadowcraft->ok() &&
                                            p()->buffs.shadow_dance->check() &&
                                            !ignore_shadowcraft ) ? 1 : 0;

  // Trigger the buff stacks for Combo Point storage 
  p()->buffs.shadow_techniques->trigger( 1 + shadowcraft_adjustment );
  p()->resource_gain( RESOURCE_ENERGY, energy_gain, p()->gains.shadow_techniques, state->action );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_shadow_techniques_cp( const action_state_t* )
{
  // 2026-08-06 -- Special case for allowing Goremaw's Bite
  if ( !p()->spec.shadow_techniques->ok() || !p()->buffs.shadow_techniques->up() ||
       ( ab::energize_amount == 0 && !( p()->bugs && ab::data().id() == p()->talent.subtlety.goremaws_bite->id() ) ) )
    return;

  auto consume_stacks = std::min( p()->buffs.shadow_techniques->check(),
                                  std::max( 0, as<int>( p()->consume_cp_max() - p()->current_cp() ) ) );
  if ( consume_stacks > 0 )
  {
    trigger_combo_point_gain( consume_stacks, p()->gains.shadow_techniques );
    p()->buffs.shadow_techniques->decrement( consume_stacks );

    if ( p()->talent.subtlety.ancient_arts_1->ok() )
    {
      const double trigger_chance = p()->talent.subtlety.ancient_arts_1->effectN( 1 ).percent() * consume_stacks;
      trigger_shadow_clone( ab::execute_state, shadow_clone_attack(), trigger_chance, 200_ms );
    }
  }

  if ( p()->talent.subtlety.ancient_arts_3->ok() &&
       p()->buffs.shadow_techniques->check() >= p()->talent.subtlety.ancient_arts_3->effectN( 1 ).base_value() )
  {
    p()->buffs.ancient_arts->trigger();
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_weaponmaster( const action_state_t* state, actions::rogue_attack_t* action )
{
  if ( !p()->talent.subtlety.weaponmaster->ok() || !ab::result_is_hit( state->result ) )
    return;

  assert( action );
  if ( !action )
    return;

  // 2022-02-24 -- 9.2 now allows this to trigger with a per-target ICD
  cooldown_t* tcd = p()->cooldowns.weaponmaster->get_cooldown( state->target );
  if ( !tcd || tcd->down() )
    return;

  if ( !trigger_shadow_clone( state, action, p()->talent.subtlety.weaponmaster->effectN( 1 ).percent(), 200_ms ) )
    return;

  p()->procs.weaponmaster->occur();
  tcd->start();

  p()->sim->print_log( "{} procs weaponmaster for {}", *p(), *this );
}

template <typename Base>
bool actions::rogue_action_t<Base>::trigger_shadow_clone( const action_state_t* state, actions::rogue_attack_t* action, double chance, timespan_t delay )
{
  assert( action );

  if ( p()->specialization() != ROGUE_SUBTLETY || !ab::result_is_hit( state->result ) || !action || chance <= 0.0 )
    return false;

  if ( !p()->rng().roll( chance ) )
    return false;

  const int trigger_cp = cast_state( state )->get_combo_points();

  p()->sim->print_log( "{} triggers shadow clone attack {} on {} with {} cp and delay of {}",
                       *p(), *action, *state->target, trigger_cp, delay );

  // Snapshot as clone attacks can benefit from buffs like Darkest Night and Cold Blood despite their delay
  auto clone_state = action->get_state();
  clone_state->target = state->target;
  action->cast_state( clone_state )->set_combo_points( trigger_cp, trigger_cp );
  action->snapshot_internal( clone_state, action->snapshot_flags, action->amount_type( clone_state ) );
  action->trigger_secondary_action( clone_state, delay );

  return true;
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_opportunity( const action_state_t* state, actions::rogue_attack_t* action, double modifier )
{
  if ( !p()->talent.outlaw.opportunity->ok() || !ab::result_is_hit( state->result ) )
    return;

  const int stacks = 1 + as<int>( p()->talent.outlaw.fan_the_hammer->effectN( 1 ).base_value() );
  double chance = p()->extra_attack_proc_chance() * modifier;
  // Legacy Azerite: Keep Your Wits About You raises the chance for Sinister Strike only.
  if ( ab::data().id() == p()->spec.sinister_strike->id() )
    chance += p()->buffs.keep_your_wits_about_you->stack_value();
  if ( p()->buffs.opportunity->trigger( stacks, buff_t::DEFAULT_VALUE(), chance ) )
  {
    if ( p()->talent.fatebound.deal_fate->ok() )
    {
      trigger_combo_point_gain( as<int>( p()->spell.deal_fate_energize->effectN( 1 ).base_value() ),
                                p()->gains.deal_fate );
    }

    if ( p()->talent.outlaw.flickering_steel->ok() )
    {
      p()->resource_gain( RESOURCE_ENERGY, p()->spec.flickering_steel_energize->effectN( 1 ).resource( RESOURCE_ENERGY ),
                          p()->gains.flickering_steel, state->action );
    }

    // Hidden Opportunity no longer strikes when it triggers the buff
    if ( action )
    {
      action->trigger_secondary_action( state->target, 300_ms );
      if ( p()->active.concealed_blunderbuss )
      {
        p()->buffs.concealed_blunderbuss->trigger();
      }
    }
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_bloodfang( const action_state_t* state )
{
  if ( !p()->legendary.essence_of_bloodfang || !p()->active.bloodfang ||
       !ab::result_is_hit( state->result ) )
    return;

  if ( ab::energize_type == action_energize::NONE || ab::energize_resource != RESOURCE_COMBO_POINT )
    return;

  if ( p()->active.bloodfang->internal_cooldown->down() )
    return;

  if ( !p()->rng().roll( p()->find_spell( 340079 )->proc_chance() ) )
    return;

  p()->active.bloodfang->execute_on_target( state->target );
  p()->active.bloodfang->internal_cooldown->start();
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_legacy_guile_charm( const action_state_t* state )
{
  if ( !p()->legendary.guile_charm || !ab::result_is_hit( state->result ) ||
       p()->buffs.guile_charm_insight_3->check() )
  {
    return;
  }

  const bool trigger_next_insight = ++p()->legendary.guile_charm_counter >= 6;
  if ( p()->buffs.guile_charm_insight_1->check() )
  {
    if ( trigger_next_insight )
      p()->buffs.guile_charm_insight_2->trigger();
    else
      p()->buffs.guile_charm_insight_1->trigger();
  }
  else if ( p()->buffs.guile_charm_insight_2->check() )
  {
    if ( trigger_next_insight )
      p()->buffs.guile_charm_insight_3->trigger();
    else
      p()->buffs.guile_charm_insight_2->trigger();
  }
  else if ( trigger_next_insight )
  {
    p()->buffs.guile_charm_insight_1->trigger();
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_restless_blades( const action_state_t* state )
{
  timespan_t v = timespan_t::from_seconds( p()->spec.restless_blades->effectN( 1 ).base_value() / 10.0 );
  
  if ( p()->buffs.roll_the_bones->check_value() >= 3 )
    v *= 1.0 + p()->spec.jackpot->effectN( 4 ).percent();

  v *= -cast_state( state )->get_combo_points();

  p()->cooldowns.adrenaline_rush->adjust( v, false );
  p()->cooldowns.between_the_eyes->adjust( v, false );
  p()->cooldowns.blade_flurry->adjust( v, false );
  p()->cooldowns.blade_rush->adjust( v, false );
  p()->cooldowns.grappling_hook->adjust( v, false );
  p()->cooldowns.killing_spree->adjust( v, false );
  p()->cooldowns.roll_the_bones->adjust( v, false );
  p()->cooldowns.sprint->adjust( v, false );

  if ( !p()->is_ptr() ) 
    p()->cooldowns.keep_it_rolling->adjust( v, false );

  p()->sim->print_log( "{} triggered Restless Blades with {}s total cooldown reduction", *p(), v );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_hand_of_fate( const action_state_t* state, bool biased, timespan_t current_delay )
{
  if ( !p()->talent.fatebound.hand_of_fate->ok() )
    return;

  if ( is_secondary_action() )
    return; // You have to actually spend the CP to get the coin - no secondary action finishers grant flips

  if ( cast_state( state )->get_combo_points() < p()->talent.fatebound.hand_of_fate->effectN( 1 ).base_value() )
    return;

  fatebound_t::coinflip_e result;

  // No stacks of either buff or equal stacks of both buffs (thanks to only using edge case)
  // Nothing to bias, just flip the coin fairly
  if ( p()->buffs.fatebound_coin_tails->total_stack() == p()->buffs.fatebound_coin_heads->total_stack() )
  {
    result = p()->rng().roll( 0.5 ) ? fatebound_t::coinflip_e::HEADS : fatebound_t::coinflip_e::TAILS;
  }
  // Flip the coin, potentially with a bias toward matching the last face flipped
  else
  {
    // 2026-12-12 -- Logs show matching bonuses are additive to each other and relative to the base 50% chance
    double matching_odds = 1.0;
    if ( biased && p()->talent.fatebound.mean_streak->ok() )
    {
      matching_odds += p()->talent.fatebound.mean_streak->effectN( 1 ).percent();
    }
    if ( p()->talent.fatebound.destiny_defined->ok() )
    {
      matching_odds += p()->talent.fatebound.destiny_defined->effectN( 3 ).percent();
    }
    if ( p()->buffs.fatebound_lucky_coin->check() )
    {
      matching_odds += p()->spell.fatebound_lucky_coin_buff->effectN( 5 ).percent();
    }

    // TODO: it's an assumption that if you have both buffs (thanks, edge case) the bias prefers the one with more stacks
    // (since the last one you hit before the edge case has to be the one with more stacks)
    const bool is_match = p()->rng().roll( 0.5 * matching_odds );
    const bool current_is_heads = p()->buffs.fatebound_coin_heads->check() > p()->buffs.fatebound_coin_tails->check();
    result = is_match ?
      current_is_heads ? fatebound_t::coinflip_e::HEADS : fatebound_t::coinflip_e::TAILS :
      current_is_heads ? fatebound_t::coinflip_e::TAILS : fatebound_t::coinflip_e::HEADS;
  }

  trigger_fatebound_coinflip( state, result, current_delay );

  if ( p()->talent.fatebound.controlled_chaos->ok() )
  {
    int streak = as<int>( p()->talent.fatebound.controlled_chaos->effectN( 1 ).base_value() );
    if ( ( p()->buffs.fatebound_coin_tails->total_stack() >= streak && result == fatebound_t::coinflip_e::HEADS ) ||
         ( p()->buffs.fatebound_coin_heads->total_stack() >= streak && result == fatebound_t::coinflip_e::TAILS ) )
    {
      // 250ms so it does not coincide with an Overflowing Purse roll at the same time for now
      trigger_fatebound_coinflip( state, result, 250_ms + current_delay );
      p()->procs.controlled_chaos->occur();
    }
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_fatebound_coinflip( const action_state_t* state, fatebound_t::coinflip_e result, timespan_t delay )
{
  auto coin_target = state->target->is_enemy() ? state->target : p()->target;
  make_event( *p()->sim, delay, [ this, coin_target, result, delay ] {
    p()->sim->print_log( "{} triggered fatebound coinflip with result '{}' and {} delay", *p(), fatebound_t::coinflip_string( result ), delay );
    if ( result == fatebound_t::coinflip_e::HEADS || result == fatebound_t::coinflip_e::EDGE )
    {
      p()->buffs.fatebound_coin_heads->increment();
      if ( result != fatebound_t::coinflip_e::EDGE )
      {
        p()->buffs.fatebound_coin_tails->expire();
      }
    }
    if ( result == fatebound_t::coinflip_e::TAILS || result == fatebound_t::coinflip_e::EDGE )
    {
      // Don't fling tails coins at enemies precombat, since that'll start combat (assume the player knows not to have an enemy targeted)
      if ( !ab::is_precombat )
      {
        p()->active.fatebound.fatebound_coin_tails->trigger_secondary_action( coin_target );
      }
      if ( result != fatebound_t::coinflip_e::EDGE )
      {
        // 2026-04-26 -- Logs suggest that the first tails attack is calculated before this fades
        p()->buffs.fatebound_coin_heads->expire( !ab::is_precombat ? 1_ms : 0_ms );
      }
    }
  } );

  if ( p()->talent.fatebound.rush_to_the_inevitable->ok() )
  {
    double energize_normal = p()->specialization() == ROGUE_ASSASSINATION
     ? p()->talent.fatebound.rush_to_the_inevitable->effectN( 1 ).base_value()
     : p()->talent.fatebound.rush_to_the_inevitable->effectN( 2 ).base_value();

    double energize_edge = p()->specialization() == ROGUE_ASSASSINATION
     ? p()->talent.fatebound.rush_to_the_inevitable->effectN( 3 ).base_value()
     : p()->talent.fatebound.rush_to_the_inevitable->effectN( 4 ).base_value();

    p()->resource_gain( RESOURCE_ENERGY, result == fatebound_t::coinflip_e::EDGE ? energize_edge : energize_normal, p()->gains.rush_to_the_inevitable );
  }

  if ( p()->talent.fatebound.lucky_coin->ok() )
  {
    if ( !p()->buffs.fatebound_lucky_coin->check() )
      p()->buffs.fatebound_coin_flips->trigger();
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_fatebound_edge_case( const action_state_t* state )
{
  if ( !p()->talent.fatebound.edge_case->ok() )
    return;

  trigger_fatebound_coinflip( state, fatebound_t::coinflip_e::EDGE );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_fazed( const action_state_t* state )
{
  if ( !p()->talent.trickster.unseen_blade->ok() )
    return;

  // The Cloud Cover aura dynamically increases the max stack of the debuff
  // This only refreshes on application, allowing a higher stack to overhang unless refreshed
  const int max_stacks = p()->spell.fazed_debuff->max_stacks() +
    ( p()->buffs.cloud_cover->up() * as<int>( p()->spell.cloud_cover_aura->effectN( 2 ).base_value() ) );

  rogue_td_t* tdata = td( state->target );
  if ( tdata->debuffs.fazed->max_stack() != max_stacks )
  {
    if ( tdata->debuffs.fazed->check() > max_stacks )
    {
      tdata->debuffs.fazed->decrement( tdata->debuffs.fazed->check() - max_stacks );
    }

    tdata->debuffs.fazed->set_max_stack( max_stacks );      
  }

  if ( p()->buffs.cloud_cover->check() )
  {
    cooldown_t* tcd = p()->cooldowns.cloud_cover->get_cooldown( state->target );
    if ( !tcd || tcd->down() )
      return;

    tcd->start();
  }

  // 2026-05-08 -- Fazed duration is reduced to 6 seconds if applied during Cloud Cover
  timespan_t duration = p()->bugs && p()->buffs.cloud_cover->check() ? 
    p()->spell.cloud_cover_buff->duration() : p()->spell.fazed_debuff->duration();

  tdata->debuffs.fazed->trigger( duration );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_relentless_strikes( const action_state_t* state )
{
  if ( !p()->talent.subtlety.relentless_strikes->ok() || !affected_by.relentless_strikes )
    return;

  double grant_energy = cast_state( state )->get_combo_points() *
    p()->spec.relentless_strikes_energize->effectN( 1 ).resource( RESOURCE_ENERGY );

  if ( grant_energy > 0 )
  {
    p()->resource_gain( RESOURCE_ENERGY, grant_energy, p()->gains.relentless_strikes, state->action );
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_blindside( const action_state_t* state )
{
  if ( !p()->talent.assassination.blindside->ok() || !ab::result_is_hit( state->result ) )
    return;

  double chance = p()->talent.assassination.blindside->effectN( 1 ).percent();
  if ( state->target->health_percentage() < p()->talent.assassination.blindside->effectN( 3 ).base_value() )
  {
    chance = p()->talent.assassination.blindside->effectN( 2 ).percent();
  }
  if ( p()->rng().roll( chance ) )
  {
    p()->buffs.blindside->trigger();
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_shadow_blades_attack( const action_state_t* state )
{
  if ( !p()->buffs.shadow_blades->check() || state->result_total <= 0 || !ab::result_is_hit( state->result ) || !procs_shadow_blades_damage() )
    return;

  // BracketSim legacy compatibility: Deeper Daggers (conduit 245) raises the
  // Shadow Blades bonus as well. Shadowlands applied it here by hand, with an
  // explicit exclusion for Gloomblade: Shadow Blades carries the "disable
  // player multipliers" flag, so the automatic path never reaches it.
  double sb_value = p()->buffs.shadow_blades->check_value();
  if ( p()->buffs.legacy_deeper_daggers->check() &&
       ab::data().id() != p()->talent.subtlety.gloomblade->id() )
  {
    sb_value *= 1.0 + p()->buffs.legacy_deeper_daggers->check_value();
  }

  p()->active.shadow_blades_attack->trigger_residual_action( state, sb_value,
                                                             false, true, nullptr, false );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_find_weakness( const action_state_t* state, timespan_t duration )
{
  if ( !ab::result_is_hit( state->result ) )
    return;

  // Subtlety duration-triggered Find Weakness applications do not require the talent
  if ( !( p()->talent.subtlety.find_weakness->ok() || duration > timespan_t::zero() ) )
    return;

  // If the new duration (e.g. from Backstab crits) is lower than the existing debuff duration, refresh without change.
  // Additionally, Subtlety-triggered debuffs are triggered with the full 30% value regardless of the talented state
  if ( duration > timespan_t::zero() && duration < p()->buffs.find_weakness->remains() )
  {
    duration = p()->buffs.find_weakness->remains();
  }

  p()->buffs.find_weakness->trigger( duration );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_master_of_shadows()
{
  // Since Stealth from expiring Vanish cannot trigger this but expire_override already treats vanish as gone, we have to do this manually using this function.
  if ( p()->in_combat && p()->talent.subtlety.master_of_shadows->ok() )
  {
    p()->buffs.master_of_shadows->trigger();
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_keep_it_rolling()
{
  if ( !p()->talent.outlaw.keep_it_rolling->ok() )
    return;

  timespan_t extend_duration = timespan_t::from_millis( p()->talent.outlaw.keep_it_rolling->effectN( 1 ).base_value() );
  debug_cast<buffs::roll_the_bones_t*>( p()->buffs.roll_the_bones )->extend_secondary_buffs( extend_duration );
  // Extend container buff so buffs.roll_the_bones->check_value() works during the extended secondary buffs
  p()->buffs.roll_the_bones->extend_duration( extend_duration );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_lingering_shadow( const action_state_t* state )
{
  if ( !p()->talent.subtlety.lingering_shadow->ok() || !ab::result_is_hit( state->result ) )
    return;

  if ( !affected_by.lingering_shadow.direct )
    return;

  int stacks = p()->buffs.lingering_shadow->stack();
  if ( stacks < 1 )
    return;

  // Tooltips imply a bonus of 1% per stack, appears to use mitigated result
  double multiplier = affected_by.lingering_shadow.direct_percent * ( stacks / 100.0 );

  // 2026-10-15 -- Lingering Shadow was still not added to the Lingering Darkness whitelists
  if ( p()->talent.deathstalker.lingering_darkness->ok() )
  {
    multiplier *= p()->buffs.lingering_darkness->stack_value_direct();
  }

  p()->active.lingering_shadow->trigger_residual_action( state, multiplier, false );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_danse_macabre( const action_state_t* s )
{
  if ( !p()->talent.subtlety.danse_macabre->ok() )
    return;

  if ( !procs_danse_macabre() )
    return;

  if ( !p()->stealthed( STEALTH_SHADOW_DANCE ) )
    return;

  if ( p()->cooldowns.dance_macabre_icd->down() )
    return;

  if ( !( cast_state( s )->get_combo_points() > 0 || ( ab::energize_type != action_energize::NONE &&
                                                       ab::energize_resource == RESOURCE_COMBO_POINT &&
                                                       ab::energize_amount > 0 ) ) )
    return;

  // 2026-12-23 -- Logs appear to support that the ICD is triggered independent of tracker state
  p()->cooldowns.dance_macabre_icd->start( timespan_t::min() );

  if ( range::contains( p()->danse_macabre_tracker, ab::data().id() ) )
    return;

  p()->sim->print_log( "{} {} triggered Danse Macabre", *p(), *this );

  p()->danse_macabre_tracker.push_back( ab::data().id() );
  p()->active.lashe_macabre->execute_on_target( s->target );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_scent_of_blood()
{
  // Legacy Azerite: Scent of Blood keeps one stack per Rupture, on its own buff,
  // so it stacks with the modern talent of the same name.
  if ( p()->azerite.scent_of_blood.ok() )
  {
    const int legacy_current = p()->buffs.legacy_scent_of_blood->check();
    const int legacy_desired = std::min<int>( p()->buffs.legacy_scent_of_blood->max_stack(),
                                              as<int>( p()->get_active_dots( td( this->target )->dots.rupture ) ) );
    if ( legacy_desired > legacy_current )
      p()->buffs.legacy_scent_of_blood->increment( legacy_desired - legacy_current );
    else if ( legacy_desired < legacy_current )
      p()->buffs.legacy_scent_of_blood->decrement( legacy_current - legacy_desired );
  }

  if ( !p()->talent.assassination.scent_of_blood->ok() )
    return;

  const int current_stacks = p()->buffs.scent_of_blood->check();
  int desired_stacks = p()->get_active_dots( td( this->target )->dots.rupture );

  desired_stacks = std::min( p()->buffs.scent_of_blood->max_stack(),
                             desired_stacks * as<int>( p()->talent.assassination.scent_of_blood->effectN( 1 ).base_value() ) );

  if ( current_stacks != desired_stacks )
  {
    p()->sim->print_log( "{} adjusting Scent of Blood stacks from {} to {}", *p(), current_stacks, desired_stacks );
  }

  if ( desired_stacks < current_stacks )
  {
    p()->buffs.scent_of_blood->decrement( current_stacks - desired_stacks );
  }
  else if ( desired_stacks > current_stacks )
  {
    p()->buffs.scent_of_blood->increment( desired_stacks - current_stacks );
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_caustic_spatter( const action_state_t* state )
{
  if ( !p()->talent.assassination.caustic_spatter->ok() || state->result_total <= 0 || !ab::result_is_hit( state->result ) )
    return;

  if ( !procs_caustic_spatter() )
    return;

  if ( p()->sim->active_enemies == 1 )
    return;

  if ( !td( state->target )->debuffs.caustic_spatter->up() )
    return;

  // 2026-05-04 -- Caustic Spatter no longer reverses out Deathmark as it did previously with Shiv
  // 2026-12-12 -- PTR "Caustic Spatter damage is now increased by damage taken increase modifiers on the initial target,
  //               such as Chaos Brand, but damage to additional targets is not modified by damage taken increases on them."
  double multiplier = p()->spec.caustic_spatter_buff->effectN( 1 ).percent();
  p()->active.caustic_spatter->trigger_residual_action( state, multiplier, !p()->is_ptr(), false);
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_caustic_spatter_debuff( const action_state_t* state )
{
  if ( !p()->talent.assassination.caustic_spatter->ok() || !ab::result_is_hit( state->result ) )
    return;

  // Caustic Spatter debuff can only exist on one target at a time
  td( state->target )->debuffs.caustic_spatter->trigger();
  for ( auto t : p()->sim->target_non_sleeping_list )
  {
    if ( t != state->target )
    {
      td( t )->debuffs.caustic_spatter->expire();
    }
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_ancient_arts( const action_state_t* )
{
  if ( !p()->talent.subtlety.ancient_arts_3->ok() || !ab::hit_any_target )
    return;

  if ( !consumes_combo_points() || !this->has_amount_result() )
    return;

  if ( !p()->buffs.ancient_arts->check() )
    return;

  // Needs to be delayed as consume_resource for finishers doesn't trigger until post-impact
  make_event( *p()->sim, [ this ] {
    if ( !p()->buffs.ancient_arts->check() )
      return;

    // TOCHECK -- Does this enforce the 5 stack criteria on the finisher or just buff application? Or both?
    auto consume_stacks = std::min( p()->buffs.shadow_techniques->check(),
                                    std::max( 0, as<int>( p()->consume_cp_max() - p()->current_cp() ) ) );
    if ( consume_stacks == 0 )
      return;
    
    trigger_combo_point_gain( consume_stacks, p()->gains.shadow_techniques_ancient_arts );
    p()->buffs.shadow_techniques->decrement( consume_stacks );

    if ( p()->talent.subtlety.ancient_arts_1->ok() )
    {
      const double trigger_chance = p()->talent.subtlety.ancient_arts_1->effectN( 1 ).percent() * consume_stacks;
      timespan_t delay = 400_ms + timespan_t::from_seconds( p()->spec.secret_technique_clone_trigger_ancient_arts->missile_speed() );
      trigger_shadow_clone( ab::execute_state, shadow_clone_attack(), trigger_chance, delay );
    }

    p()->buffs.ancient_arts->expire();
  } );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_cut_to_the_chase( const action_state_t* state )
{
  if ( !p()->spell.cut_to_the_chase->ok() || !ab::result_is_hit( state->result ) )
    return;

  if ( !consumes_combo_points() )
    return;

  double extend_duration = p()->spell.cut_to_the_chase->effectN( 1 ).base_value() * cast_state( state )->get_combo_points();
  // Max duration it extends to is the maximum possible full pandemic duration, i.e. around 46s without and 54s with Deeper Stratagem.
  timespan_t max_duration = ( p()->consume_cp_max() + 1 ) * p()->buffs.slice_and_dice->data().duration() * 1.3;
  timespan_t effective_extend = std::min( timespan_t::from_seconds( extend_duration ), max_duration - p()->buffs.slice_and_dice->remains() );
  p()->buffs.slice_and_dice->extend_duration_or_trigger( effective_extend );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_cloud_cover( const action_state_t* state )
{
  if ( !p()->talent.trickster.cloud_cover->ok() || !ab::result_is_hit( state->result ) )
    return;

  if ( !p()->buffs.cloud_cover->check() )
    return;

  trigger_fazed( state );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_deathstalkers_mark( const action_state_t* state, bool ignore_cp )
{
  if ( !p()->talent.deathstalker.deathstalkers_mark->ok() )
    return;

  if ( !consumes_combo_points() && !ignore_cp )
    return;

  // Darkest Night checks take priority and no stacks can be removed if Darkest Night is active
  if ( p()->buffs.darkest_night->check() && !ignore_cp )
  {
    if ( affected_by.darkest_night && cast_state( state )->get_combo_points() >= COMBO_POINT_MAX )
    {
      trigger_deathstalkers_mark_debuff( state, true );
      p()->buffs.darkest_night->expire( 1_ms ); // Expire with delay for Shadowy Finishers and Shadow Clones
    }

    return;
  }

  // 2025-06-28 -- Deathstalker's Mark can be consumed via Symbols of Death with the TWW3 4pc set bonus
  player_t* mark_target = state->target->is_enemy() ? state->target : p()->target;
  if ( p()->get_target_data( mark_target )->debuffs.deathstalkers_mark->check() &&
       ( ignore_cp || cast_state( state )->get_combo_points() >= as<int>( p()->talent.deathstalker.deathstalkers_mark->effectN( 2 ).base_value() ) ) )
  {
    p()->get_target_data( mark_target )->debuffs.deathstalkers_mark->decrement();
    p()->buffs.unshakeable_drive->trigger();
    p()->active.deathstalker.deathstalkers_mark->execute_on_target( mark_target );

    if ( p()->talent.deathstalker.mass_casualty->ok() && p()->sim->active_enemies > 1 &&
         ( p()->specialization() == ROGUE_ASSASSINATION || ab::data().id() == p()->spec.black_powder->id() ) )
    {
      p()->active.deathstalker.mass_casualty->execute_on_target( mark_target );
    }

    if ( p()->talent.deathstalker.shadewalker->ok() )
    {
      p()->cooldowns.shadowstep->adjust( p()->talent.deathstalker.shadewalker->effectN( 1 ).time_value() );
    }

    if ( p()->talent.deathstalker.darkest_night->ok() && !p()->deathstalkers_mark_debuff->check() )
    {
      p()->resource_gain( RESOURCE_ENERGY, p()->spell.darkest_night_buff->effectN( 1 ).resource(), p()->gains.darkest_night );
      // Needs to be delayed so that Shadowed Finishers casts don't immediately benefit
      make_event( *p()->sim, 1_ms, [ this ] {
        p()->buffs.darkest_night->trigger();
      } );
    }
  }
}

template <typename Base>
bool actions::rogue_action_t<Base>::trigger_deathstalkers_mark_debuff( const action_state_t* state, bool from_darkest_night )
{
  if ( !p()->talent.deathstalker.deathstalkers_mark->ok() )
    return false;

  buff_t*& debuff = p()->deathstalkers_mark_debuff;
  if ( debuff && debuff->check() )
  {
    // 2024-06-25 -- Can no longer be re-applied if the target has a Deathstalker's Mark
    if ( debuff->player == state->target )
      return false;

    debuff->expire();
  }

  const int stacks = as<int>( from_darkest_night ? p()->spell.darkest_night_buff->effectN( 3 ).base_value() :
                              p()->talent.deathstalker.deathstalkers_mark->effectN( 1 ).base_value() );

  debuff = p()->get_target_data( state->target )->debuffs.deathstalkers_mark;
  debuff->trigger( stacks );

  // MIDNIGHT TOCHECK -- Is this just normal applications or also Darkest Night?
  if ( p()->talent.deathstalker.quietus_celeris->ok() )
  {
    const double consume_chance = p()->talent.deathstalker.quietus_celeris->effectN( 1 ).base_value() /
      p()->talent.deathstalker.quietus_celeris->effectN( 2 ).base_value();

    if ( p()->rng().roll( consume_chance ) )
    {
      trigger_deathstalkers_mark( state, true );
    }
  }

  return true;
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_unseen_blade( const action_state_t* state )
{
  if ( !p()->talent.trickster.unseen_blade->ok() || !ab::result_is_hit( state->result ) )
    return;

  if ( p()->cooldowns.unseen_blade_icd->down() )
    return;

  if ( p()->buffs.unseen_blade_cd->check() && !p()->buffs.disorienting_strikes->check() )
    return;

  assert( p()->active.trickster.unseen_blade );

  p()->cooldowns.unseen_blade_icd->start();

  p()->active.trickster.unseen_blade->execute_on_target( state->target );

  if ( p()->talent.trickster.flashing_steel->ok() &&
       p()->rng().roll( p()->talent.trickster.flashing_steel->effectN( 2 ).percent() ) )
  {
    p()->active.trickster.unseen_blade->execute_on_target( state->target );
  }

  if ( p()->buffs.disorienting_strikes->check() )
    p()->buffs.disorienting_strikes->decrement();
  else
    p()->buffs.unseen_blade_cd->trigger();
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_nimble_flurry( const action_state_t* state )
{
  // Outlaw gains a bonus to Blade Flurry instead of triggering this effect
  if ( !p()->talent.trickster.nimble_flurry->ok() || p()->specialization() != ROGUE_SUBTLETY )
    return;

  if ( !procs_nimble_flurry() )
    return;

  if ( p()->sim->active_enemies == 1 )
    return;

  if ( !ab::result_is_hit( state->result ) || !p()->buffs.flawless_form->check() )
    return;

  double multiplier = p()->talent.trickster.nimble_flurry->effectN( 3 ).percent();

  // 2025-08-02 -- Not yet in spell data descriptions, but in patch notes and appears to work
  // MIDNIGHT TOCHECK -- Is this still true?
  if ( p()->buffs.shadow_blades->check() )
  {
    multiplier *= 1.0 + p()->buffs.shadow_blades->check_value();
  }

  p()->active.trickster.nimble_flurry->trigger_residual_action( state, multiplier );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_scoundrel_strike( const action_state_t* state, actions::rogue_attack_t* action )
{
  if ( !p()->talent.outlaw.gravedigger_2->ok() )
    return;

  if ( !ab::result_is_hit( state->result ) )
    return;

  int cp_spend = cast_state( state )->get_combo_points();

  // 2026-12-12 -- Coup de Grace CP bonus does not appear to work on Apex mechanics
  if ( p()->bugs && ab::data().id() == p()->spell.coup_de_grace->id() )
  {
    cp_spend -= as<int>( p()->talent.trickster.coup_de_grace->effectN( 3 ).base_value() );
  }

  if ( cp_spend >= p()->talent.outlaw.gravedigger_2->effectN( 1 ).base_value() )
  {
    action->trigger_secondary_action( state->target, 200_ms );
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_palmed_bullets( const action_state_t* state )
{
  if ( !p()->talent.outlaw.gravedigger_3->ok() )
    return;

  if ( !ab::result_is_hit( state->result ) )
    return;

  int cp_spend = cast_state( state )->get_combo_points();

  // 2026-12-12 -- Coup de Grace CP bonus does not appear to work on Apex mechanics
  if ( p()->bugs && ab::data().id() == p()->spell.coup_de_grace->id() )
  {
    cp_spend -= as<int>( p()->talent.trickster.coup_de_grace->effectN( 3 ).base_value() );
  }

  if ( p()->rng().roll( p()->talent.outlaw.gravedigger_3->effectN( 1 ).percent() * cp_spend ) )
  {
    p()->buffs.palmed_bullets->trigger();
  }
}

// BracketSim legacy compatibility: charge N combo points from a legacy source.
// It reuses the Supercharger buffs rather than a parallel set, so everything
// downstream - current_effective_cp, consume_supercharger, the procs - already
// understands them.
void rogue_t::trigger_legacy_animacharge( int count )
{
  for ( buff_t* b : buffs.supercharger )
  {
    if ( count <= 0 )
      return;

    if ( !b->check() )
    {
      b->trigger();
      count--;
    }
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_supercharger()
{
  if ( !p()->talent.rogue.supercharger->ok() )
    return;


  double trigger_buffs = p()->talent.rogue.supercharger->effectN( 1 ).base_value();
  for ( buff_t* b : p()->buffs.supercharger )
  {
    if ( trigger_buffs <= 0 )
      return;

    if ( !b->check() )
    {
      b->trigger();
      trigger_buffs--;
    }
  }

  if ( trigger_buffs > 0 )
  {
    p()->procs.supercharger_wasted->occur();
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::consume_supercharger( const action_state_t* state )
{
  // BracketSim legacy compatibility: a point charged by legacy Echoing
  // Reprimand has to be consumable too, and that rogue may have no talent.
  if ( ( !p()->talent.rogue.supercharger->ok() && !p()->legacy_covenant.echoing_reprimand->ok() ) ||
       !consumes_supercharger() )
    return;

  const auto rs = cast_state( state );

  // BracketSim legacy (25 Nov 2026 audit #48): spend the matching Shadowlands Echoing Reprimand buff.
  if ( buff_t* er = p()->legacy_echoing_reprimand_matches( rs->get_combo_points( true ) ) )
  {
    if ( rs->get_combo_points() > rs->get_combo_points( true ) )
    {
      er->expire();
      supercharged_cp_proc->occur();
      return;
    }
  }

  if ( rs->get_combo_points() > rs->get_combo_points( true ) )
  {
    // Consume from the end of the list
    for ( auto it = p()->buffs.supercharger.rbegin(); it != p()->buffs.supercharger.rend(); ++it )
    {
      if ( ( *it )->check() )
      {
        ( *it )->expire();
        supercharged_cp_proc->occur();
        p()->buffs.echoing_reprimand->trigger();
        break;
      }
    }
  }
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_echoing_reprimand( const action_state_t* state )
{
  if ( !p()->talent.rogue.echoing_reprimand->ok() )
    return;

  if ( !p()->buffs.echoing_reprimand->check() )
    return;

  p()->active.echoing_reprimand->execute_on_target( state->target );
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_secondary_poisoning( const action_state_t* state )
{
  if ( !p()->talent.assassination.secondary_poisoning->ok() )
    return;

  if ( state->n_targets != 1 )
    return;

  if ( !p()->rng().roll( p()->talent.assassination.secondary_poisoning->effectN( 1 ).percent() ) )
    return;

  for ( auto t : ab::target_list() )
  {
    if ( t != state->target )
    {
      p()->active.secondary_poisoning->execute_on_target( t );
      ab::execute_on_target( t );
      break;
    }
  }
}

template<typename Base>
void actions::rogue_action_t<Base>::trigger_cold_blood( const action_state_t* state )
{
  if ( !p()->talent.rogue.cold_blooded_killer->ok() )
    return;

  if ( !procs_cold_blood( state ) )
    return;

  if ( state->result != RESULT_CRIT )
    return;

  p()->buffs.cold_blood->trigger();
}

template <typename Base>
void actions::rogue_action_t<Base>::trigger_goremaws_bite( const action_state_t* state )
{
  if ( !p()->talent.subtlety.goremaws_bite->ok() || !ab::result_is_hit( state->result ) )
    return;

  if ( state->result_total <= 0 )
    return;

  if ( p()->get_active_dots( td( this->target )->dots.goremaws_bite ) == 0 )
    return;

  // TOCHECK -- Using combo point state for now, may need to have a manual procs_goremaws_bite() function
  if ( cast_state( state )->get_combo_points() == 0 )
    return;

  // Damage multiplier is handled in the base_multiplier of goremaws_bite_finisher_damage_t
  p()->active.goremaws_bite->trigger_residual_action( state );
}

// ==========================================================================
// Rogue Targetdata Definitions
// ==========================================================================

rogue_td_t::rogue_td_t( player_t* target, rogue_t* source ) :
  actor_target_data_t( target, source ),
  dots( dots_t() ),
  debuffs( debuffs_t() )
{
  dots.deadly_poison            = target->get_dot( "deadly_poison_dot", source );
  dots.deathmark                = target->get_dot( "deathmark", source );
  dots.garrote                  = target->get_dot( "garrote", source );
  dots.goremaws_bite            = target->get_dot( "goremaws_bite", source );
  dots.internal_bleeding        = target->get_dot( "internal_bleeding", source );
  dots.kingsbane                = target->get_dot( "kingsbane", source );
  dots.mutilated_flesh          = target->get_dot( "mutilated_flesh", source );
  dots.rupture                  = target->get_dot( "rupture", source );

  debuffs.wound_poison          = new buffs::wound_poison_t( *this );
  debuffs.atrophic_poison       = new buffs::atrophic_poison_t( *this );
  debuffs.crippling_poison      = new buffs::crippling_poison_t( *this );
  debuffs.numbing_poison        = new buffs::numbing_poison_t( *this );

  debuffs.amplifying_poison = make_buff( *this, "amplifying_poison", source->spec.amplifying_poison_debuff );
  debuffs.legacy_vendetta = make_buff( *this, "vendetta" )
                                ->set_duration( 20_s )
                                ->set_default_value( 0.30 )
                                ->set_chance( source->specialization() == ROGUE_ASSASSINATION &&
                                              source->find_azerite_essence( "Vision of Perfection" ).is_major() );
  debuffs.legacy_well_placed_steel = make_buff( *this, "legacy_well_placed_steel" )
                                         ->set_duration( 8_s )
                                         ->set_default_value( source->legacy_conduits.percent( 238 ) )
                                         ->set_chance( source->legacy_conduits.has( 238 ) ? 1.0 : 0.0 );
  debuffs.banshees_blight = source->legacy_banshees_blight.strike
    ? make_buff( *this, "banshees_blight", source->find_spell( 358090 ) )
    : make_buff( *this, "banshees_blight" )->set_quiet( true );
  
  // BracketSim legacy compatibility: Toxic Onslaught's Vendetta is Deathmark now - base spell when not talented.
  const spell_data_t* dm = ( !source->talent.assassination.deathmark->ok() && source->legendary.toxic_onslaught )
                               ? source->find_spell( 360194 ) : source->talent.assassination.deathmark.spell();
  debuffs.deathmark = make_buff<damage_buff_t>( *this, "deathmark", dm, false )
    ->set_direct_mod( dm, 2 );
  debuffs.deathmark->set_cooldown( timespan_t::zero() );

  debuffs.caustic_spatter = make_buff( *this, "caustic_spatter", source->spec.caustic_spatter_buff )
    ->set_refresh_behavior( buff_refresh_behavior::DURATION ); // TOCHECK

  debuffs.deathstalkers_mark = make_buff( *this, "deathstalkers_mark", source->spell.deathstalkers_mark_debuff );
  debuffs.fazed = make_buff<damage_buff_t>( *this, "fazed", source->spell.fazed_debuff );
  debuffs.fazed->set_refresh_behavior( buff_refresh_behavior::DURATION );
  // Set initial max stack to the max Cloud Cover stacks for stack_uptime tracking
  // This will be resized dynamically in trigger_fazed()
  if ( source->talent.trickster.cloud_cover->ok() )
  {
    const int max_stacks = source->spell.fazed_debuff->max_stacks() +
      as<int>( source->spell.cloud_cover_aura->effectN( 2 ).base_value() );
    debuffs.fazed->set_max_stack( max_stacks );
  }

  // Type-Based Tracking for Accumulators
  bleeds = { dots.deathmark, dots.garrote, dots.internal_bleeding, dots.rupture, dots.mutilated_flesh };
  poison_dots = { dots.deadly_poison }; // 2026-08-31 -- Kingsbane no longer contributes
  poison_debuffs = { debuffs.atrophic_poison, debuffs.crippling_poison, debuffs.numbing_poison,
                     debuffs.wound_poison, debuffs.amplifying_poison };

  // Callbacks ================================================================

  // BracketSim legacy (25 Nov 2026 audit #50): a target that dies with Sepsis on it refunds 30 s of the cooldown
  // (328305 effect 3) and grants Toxic Onslaught (9.2.7 sc_rogue.cpp:6819-6827).
  if ( source->legacy_covenant.sepsis->ok() )
  {
    target->register_on_demise_callback( source, [ source ]( player_t* t ) {
      if ( source->sim->event_mgr.canceled )
        return;
      dot_t* d = t->find_dot( "sepsis", source );
      if ( !d || !d->is_ticking() )
        return;
      double sec = source->legacy_covenant.sepsis->effectN( 3 ).base_value();
      source->get_cooldown( "sepsis" )->adjust( -timespan_t::from_seconds( sec > 0 ? sec : 30.0 ) );
      if ( source->legendary.toxic_onslaught )
      {
        timespan_t dur = timespan_t::from_millis( source->find_spell( 354473 )->effectN( 1 ).base_value() );
        if ( dur <= 0_ms )
          dur = 10_s;
        auto spec = source->specialization();
        if ( spec == ROGUE_ASSASSINATION || spec == ROGUE_SUBTLETY )
          source->buffs.adrenaline_rush->extend_duration_or_trigger( dur );
        if ( spec == ROGUE_ASSASSINATION || spec == ROGUE_OUTLAW )
          source->buffs.shadow_blades->extend_duration_or_trigger( dur );
      }
    } );
  }

  // Venomous Wounds Energy Refund
  if ( source->talent.assassination.venomous_wounds->ok() )
  {
    target->register_on_demise_callback( source, [ source ]( player_t* target ) { 
      source->trigger_venomous_wounds_death( target );
    } );
  }

  // Darkest Night On-Death Buff Trigger
  if ( source->talent.deathstalker.darkest_night->ok() )
  {
    target->register_on_demise_callback( source, [ this, source ]( player_t* ) {
      if ( debuffs.deathstalkers_mark->check() )
      {
        source->resource_gain( RESOURCE_ENERGY, source->spell.darkest_night_buff->effectN( 1 ).resource(), source->gains.darkest_night );
        source->buffs.darkest_night->trigger();
      }
    } );
  }

  // Negotiable Contract DoT Trigger
  if ( source->talent.assassination.negotiable_contract->ok() )
  {
    target->register_on_demise_callback( source, [ this, source ]( player_t* target ) {
      if ( dots.deathmark->is_ticking() )
      {
        for ( auto* t : source->sim->target_non_sleeping_list )
        {
          if ( !t->is_enemy() || t == target )
            continue;

          dots.deathmark->copy( t, DOT_COPY_START );
          source->sim->print_log( "{} replicated {} on {} to {} with remaining duration of {}",
                                  *source, *dots.deathmark, *target, *t, dots.deathmark->remains() );
          break;
        }
      }
    } );
  }
}

// ==========================================================================
// Rogue Character Definition
// ==========================================================================

// rogue_t::composite_attribute_multiplier ==================================

double rogue_t::composite_attribute_multiplier( attribute_e a ) const
{
  double am = player_t::composite_attribute_multiplier( a );

  return am;
}

// rogue_t::composite_melee_auto_attack_speed ===============================

double rogue_t::composite_melee_auto_attack_speed() const
{
  double h = player_t::composite_melee_auto_attack_speed();

  if ( buffs.slice_and_dice->up() )
  {
    double buff_value = buffs.slice_and_dice->check_value() +
      ( talent.rogue.swift_slasher->ok() ? ( 1.0 / cache.attack_haste() ) - 1.0 : 0.0 );
    h *= 1.0 / ( 1.0 + buff_value );
  }

  if ( buffs.adrenaline_rush->check() )
  {
    h *= 1.0 / ( 1.0 + buffs.adrenaline_rush->check_value() );
  }

  if ( talent.subtlety.warning_signs->ok() && buffs.shadow_dance->up() )
  {
    h *= 1.0 / ( 1.0 + spec.shadow_dance->effectN( 8 ).percent() );
  }

  return h;
}

// rogue_t::composite_melee_haste ==========================================

double rogue_t::composite_melee_haste() const
{
  double h = player_t::composite_melee_haste();

  return h;
}

// rogue_t::composite_spell_haste ==========================================

double rogue_t::composite_spell_haste() const
{
  double h = player_t::composite_spell_haste();

  return h;
}

// rogue_t::composite_melee_crit_chance =========================================

double rogue_t::composite_melee_crit_chance() const
{
  double crit = player_t::composite_melee_crit_chance();

  return crit;
}

// rogue_t::composite_spell_crit_chance =========================================

double rogue_t::composite_spell_crit_chance() const
{
  double crit = player_t::composite_spell_crit_chance();

  return crit;
}

// rogue_t::composite_damage_versatility ===================================

double rogue_t::composite_damage_versatility() const
{
  double cdv = player_t::composite_damage_versatility();

  // BracketSim legacy compatibility (audit 4, 11 Nov 2026): Obedience - "Flagellation now also increases your
  // Versatility" by 323654 effect 5 per stack: 0.5 in the 9.2.7 data (Shadowlands read effectN( 5 ).percent()); this
  // build's copy of the row shows it rounded to 1, so the archived 0.5 is used. Both the buff and its 12 sec persist.
  if ( legendary.obedience )
  {
    if ( buffs.legacy_flagellation && buffs.legacy_flagellation->check() )
      cdv += buffs.legacy_flagellation->check() * 0.005;
    if ( buffs.legacy_flagellation_persist && buffs.legacy_flagellation_persist->check() )
      cdv += buffs.legacy_flagellation_persist->check() * 0.005;
  }

  return cdv;
}

// rogue_t::composite_heal_versatility =====================================

double rogue_t::composite_heal_versatility() const
{
  double chv = player_t::composite_heal_versatility();

  return chv;
}

// rogue_t::composite_leech ===============================================

double rogue_t::composite_leech() const
{
  double l = player_t::composite_leech();

  return l;
}

// rogue_t::matching_gear_multiplier ========================================

double rogue_t::matching_gear_multiplier( attribute_e attr ) const
{
  return player_t::matching_gear_multiplier( attr );
}

// rogue_t::composite_player_multiplier =====================================

double rogue_t::composite_player_multiplier( school_e school ) const
{
  double m = player_t::composite_player_multiplier( school );


  if ( legendary.guile_charm )
  {
    m *= 1.0 + buffs.guile_charm_insight_1->value();
    m *= 1.0 + buffs.guile_charm_insight_2->value();
    m *= 1.0 + buffs.guile_charm_insight_3->value();
  }

  if ( legendary.celerity && buffs.adrenaline_rush->check() )
  {
    m *= 1.0 + find_spell( 340087 )->effectN( 1 ).percent();
  }

  // BracketSim legacy compatibility: Deeper Daggers conduit - 25 Nov 2026 audit #53: no longer all Shadow damage; see
  // rogue_action_t::legacy_deeper_daggers_multiplier.

  return m;
}

// rogue_t::composite_player_pet_damage_multiplier ==========================

double rogue_t::composite_player_pet_damage_multiplier( const action_state_t* s, bool guardian ) const
{
  double m = player_t::composite_player_pet_damage_multiplier( s, guardian );

  return m;
}

// rogue_t::composite_player_target_multiplier ==============================

double rogue_t::composite_player_target_multiplier( player_t* target, school_e school ) const
{
  double m = player_t::composite_player_target_multiplier( target, school );

  // BracketSim legacy: Vendetta (79140, 9.2.7) - "increasing the damage your abilities and auto attacks deal to the
  // target by 30%".
  if ( auto tdata = find_target_data( target ); tdata && tdata->debuffs.legacy_vendetta->check() )
    m *= 1.0 + tdata->debuffs.legacy_vendetta->check_value();

  // BracketSim legacy compatibility: Well-Placed Steel (conduit 238) - Nature damage against Shiv's target.
  if ( legacy_conduits.has( 238 ) && dbc::is_school( school, SCHOOL_NATURE ) )
  {
    if ( auto tdata = find_target_data( target ); tdata && tdata->debuffs.legacy_well_placed_steel->check() )
      m *= 1.0 + tdata->debuffs.legacy_well_placed_steel->check_value();
  }

  return m;
}

// rogue_t::composite_player_target_crit_chance =============================

double rogue_t::composite_player_target_crit_chance( player_t* target ) const
{
  double c = player_t::composite_player_target_crit_chance( target );

  return c;
}

// rogue_t::composite_player_target_armor ===================================

double rogue_t::composite_player_target_armor( player_t* target ) const
{
  double a = player_t::composite_player_target_armor( target );

  a *= 1.0 - buffs.find_weakness->value();

  return a;
}

// rogue_t::default_flask ===================================================

std::string rogue_t::default_flask() const
{
  return rogue_apl::flask( this );
}

// rogue_t::default_potion ==================================================

std::string rogue_t::default_potion() const
{
  return rogue_apl::potion( this );
}

// rogue_t::default_food ====================================================

std::string rogue_t::default_food() const
{
  return rogue_apl::food( this );
}

// rogue_t::default_rune ====================================================

std::string rogue_t::default_rune() const
{
  return rogue_apl::rune( this );
}

// rogue_t::default_temporary_enchant =======================================

std::string rogue_t::default_temporary_enchant() const
{
  return rogue_apl::temporary_enchant( this );
}

// rogue_t::init_actions ====================================================

void rogue_t::init_action_list()
{
  if ( main_hand_weapon.type == WEAPON_NONE )
  {
    if ( !quiet )
      sim->errorf( "Player %s has no weapon equipped at the Main-Hand slot.", name() );
    quiet = true;
    return;
  }

  if ( !action_list_str.empty() )
  {
    player_t::init_action_list();
    return;
  }

  clear_action_priority_lists();

  if ( specialization() == ROGUE_ASSASSINATION )
  {
    rogue_apl::assassination( this );
  }
  else if ( specialization() == ROGUE_OUTLAW )
  {
    rogue_apl::outlaw( this );
  }
  else if ( specialization() == ROGUE_SUBTLETY )
  {
    rogue_apl::subtlety( this );
  }

  use_default_action_list = true;

  player_t::init_action_list();
}

// rogue_t::action_names_from_spell_id ====================================================

std::vector<std::string> rogue_t::action_names_from_spell_id( unsigned int spell_id ) const
{
  auto name = find_spell( spell_id )->name_cstr();
  auto splits = util::string_split( util::tokenize_fn( name ), "_" );
  auto fragment = !splits.empty() ? splits[ 0 ] : "";

  std::string poison_type = "";
  switch ( spell_id )
  {
  case 2823:   // deadly poison
  case 315584: // instant poison
  case 381664: // amplifying poison
  case 8679:   // wound poison
    poison_type = "lethal";
    break;
  case 381637: // atrophic poison
  case 3408:   // crippling poison
  case 5761:   // numbing poison
    poison_type = "nonlethal";
    break;
  default:
    break;
  }

  // Just return nothing for apply_poison for now because the conditions are nonsense
  if ( !poison_type.empty() )
    return {}; // return { fmt::format( "apply_poison,{}={}", type, fragment ) };

  if ( spell_id == 196819 && specialization() == ROGUE_OUTLAW )
    return { "dispatch", "coup_de_grace" };
  if ( spell_id == 196819 && specialization() == ROGUE_SUBTLETY )
    return { "eviscerate", "coup_de_grace" };
  if ( spell_id == 196819 && specialization() == ROGUE_ASSASSINATION )
    return { "envenom", "coup_de_grace" };

  if ( spell_id == 1752 && specialization() == ROGUE_ASSASSINATION )
    return { "mutilate" };
  if ( spell_id == 1752 && specialization() == ROGUE_SUBTLETY )
    return { "backstab", "gloomblade" };

  return player_t::action_names_from_spell_id( spell_id );
}

// rogue_t::action_names_from_spell_id ====================================================

parsed_assisted_combat_rule_t rogue_t::parse_assisted_combat_rule( const assisted_combat_rule_data_t& rule,
                                                                   const assisted_combat_step_data_t& step ) const
{
  if ( rule.condition_type == AC_AURA_MISSING_PLAYER )
  {
    switch ( rule.condition_value_1 )
    {
      case 2823:    // deadly poison
      case 315584:  // instant poison
      case 381664:  // amplifying poison
      case 8679:    // wound poison
      case 381637:  // atrophic poison
      case 3408:    // crippling poison
      case 5761:    // numbing poison
        return { "1",
                 "apply_poison may only be executed once per iteration, so we do not need to condition based on poison "
                 "status." };
      default:
        break;
    }
  }

  if ( rule.condition_type == AC_TARGET_COUNT_NEAR_TARGET_GREATER ||
       rule.condition_type == AC_TARGET_COUNT_NEAR_PLAYER_GREATER )
    return fmt::format( "active_enemies>={}", rule.condition_value_1 );

  if ( rule.condition_type == AC_COMBO_POINTS_GREATER )
    return fmt::format( "effective_combo_points>={}", rule.condition_value_1 );

  if ( rule.condition_type == AC_COMBO_POINTS_LESS )
    return fmt::format( "effective_combo_points<={}", rule.condition_value_1 );

  // Stealth + Vanish checks
  if ( rule.condition_type == AC_AURA_ON_PLAYER && ( rule.condition_value_1 == 1784 || rule.condition_value_1 == 115191 || rule.condition_value_1 == 11327 ) )
    return { "stealthed.basic", "Generic stealth check replacement expression for multiple buff checks", true, false };

  if ( rule.condition_type == AC_AURA_ON_PLAYER && rule.condition_value_1 == 51667 )
    return { "1", "Checks if the automatically learned passive Cut to the Chase is known. Assumed to be strictly true." };

  if ( rule.condition_type == AC_AURA_MISSING_PLAYER && rule.condition_value_1 == 51667 )
    return { "0", "Checks if the automatically learned passive Cut to the Chase is known. Assumed to be strictly false." };

  if ( rule.condition_type == AC_AURA_ON_PLAYER && rule.condition_value_1 == 462128 )
    return "action.coup_de_grace.ready";

  return player_t::parse_assisted_combat_rule( rule, step );
}

// rogue_t::init_blizzard_action_list =====================================================

void rogue_t::init_blizzard_action_list()
{
  player_t::init_blizzard_action_list();

  // Replacement for Blizzard's nonsensical apply_poison logic
  action_priority_list_t* precombat = get_action_priority_list( "precombat" );
  precombat->add_action( "apply_poison" );

  if ( use_cds_with_blizzard_action_list )
  {
    action_priority_list_t* cooldowns = get_action_priority_list( "cooldowns" );

    switch ( specialization() )
    {
      case ROGUE_ASSASSINATION:
        cooldowns->add_action( "vanish,if=!stealthed.all" );
        cooldowns->add_action( "deathmark,if=!talent.kingsbane|cooldown.kingsbane.ready" );
        break;
      case ROGUE_OUTLAW:
        cooldowns->add_action( "adrenaline_rush,if=!buff.adrenaline_rush.up" );
        cooldowns->add_action( "vanish,if=!stealthed.all" );
        cooldowns->add_action( "keep_it_rolling,if=rtb_buffs>=4" );
        break;
      case ROGUE_SUBTLETY:
        cooldowns->add_action( "shadow_blades,if=buff.shadow_dance.up" );
        break;
      default:
        break;
    }
  }
}

// rogue_t::create_action  ==================================================

action_t* rogue_t::create_action( util::string_view name, util::string_view options_str )
{
  using namespace actions;

  // BracketSim legacy compatibility: Shadowlands covenant abilities.
  if ( name == "echoing_reprimand" && legacy_covenant.echoing_reprimand->ok() )
    return new legacy_echoing_reprimand_t( name, this, options_str );
  if ( name == "flagellation" && legacy_covenant.flagellation->ok() )
    return new legacy_flagellation_t( name, this, options_str );
  if ( name == "serrated_bone_spike" && legacy_covenant.serrated_bone_spike->ok() )
    return new legacy_serrated_bone_spike_t( name, this, options_str );
  if ( name == "sepsis" && legacy_covenant.sepsis->ok() )
    return new legacy_sepsis_t( name, this, options_str );

  if ( name == "adrenaline_rush"        ) return new adrenaline_rush_t        ( name, this, options_str );
  if ( name == "ambush"                 ) return new ambush_t                 ( name, this, options_str );
  if ( name == "apply_poison"           ) return new apply_poison_t           ( this, options_str );
  if ( name == "auto_attack"            ) return new auto_melee_attack_t      ( this, options_str );
  if ( name == "backstab"               ) return new backstab_t               ( name, this, options_str );
  if ( name == "between_the_eyes"       ) return new between_the_eyes_t       ( name, this, options_str );
  if ( name == "black_powder"           ) return new black_powder_t           ( name, this, options_str );
  if ( name == "blade_flurry"           ) return new blade_flurry_t           ( name, this, options_str );
  if ( name == "blade_rush"             ) return new blade_rush_t             ( name, this, options_str );
  if ( name == "cheap_shot"             ) return new cheap_shot_t             ( name, this, options_str );
  if ( name == "coup_de_grace"          ) return new coup_de_grace_t          ( name, this, options_str );
  if ( name == "crimson_tempest"        ) return new crimson_tempest_t        ( name, this, options_str );
  if ( name == "deathmark"              ) return new deathmark_t              ( name, this, options_str );
  if ( name == "detection"              ) return new detection_t              ( name, this, options_str );
  if ( name == "distract"               ) return new distract_t               ( name, this, options_str );
  if ( name == "dispatch"               ) return new dispatch_t               ( name, this, options_str );
  if ( name == "envenom"                ) return new envenom_t                ( name, this, options_str );
  if ( name == "eviscerate"             ) return new eviscerate_t             ( name, this, options_str );
  if ( name == "fan_of_knives"          ) return new fan_of_knives_t          ( name, this, options_str );
  if ( name == "feint"                  ) return new feint_t                  ( name, this, options_str );
  if ( name == "garrote"                ) return new garrote_t                ( name, this, spec.garrote, options_str );
  if ( name == "goremaws_bite"          ) return new goremaws_bite_t          ( name, this, options_str );
  if ( name == "gouge"                  ) return new gouge_t                  ( name, this, options_str );
  if ( name == "gloomblade"             ) return new gloomblade_t             ( name, this, options_str );
  if ( name == "keep_it_rolling"        ) return new keep_it_rolling_t        ( name, this, options_str );
  if ( name == "kick"                   ) return new kick_t                   ( name, this, options_str );
  if ( name == "kidney_shot"            ) return new kidney_shot_t            ( name, this, options_str );
  if ( name == "killing_spree"          ) return new killing_spree_t          ( name, this, options_str );
  if ( name == "kingsbane"              ) return new kingsbane_t              ( name, this, options_str );
  if ( name == "mutilate"               ) return new mutilate_t               ( name, this, options_str );
  if ( name == "pistol_shot"            ) return new pistol_shot_t            ( name, this, options_str );
  if ( name == "poisoned_knife"         ) return new poisoned_knife_t         ( name, this, options_str );
  if ( name == "preparation"            ) return new preparation_t            ( name, this, options_str );
  if ( name == "roll_the_bones"         ) return new roll_the_bones_t         ( name, this, options_str );
  if ( name == "rupture"                ) return new rupture_t                ( name, this, spec.rupture, options_str );
  if ( name == "secret_technique"       ) return new secret_technique_t       ( name, this, options_str );
  if ( name == "shadow_blades"          ) return new shadow_blades_t          ( name, this, options_str );
  if ( name == "shadow_dance"           ) return new shadow_dance_t           ( name, this, options_str );
  if ( name == "shadowstep"             ) return new shadowstep_t             ( name, this, options_str );
  if ( name == "shadowstrike"           ) return new shadowstrike_t           ( name, this, options_str );
  if ( name == "shuriken_storm"         ) return new shuriken_storm_t         ( name, this, options_str );
  if ( name == "shuriken_toss"          ) return new shuriken_toss_t          ( name, this, options_str );
  if ( name == "sinister_strike"        ) return new sinister_strike_t        ( name, this, options_str );
  if ( name == "slice_and_dice"         ) return new slice_and_dice_t         ( name, this, options_str );
  if ( name == "sprint"                 ) return new sprint_t                 ( name, this, options_str );
  if ( name == "stealth"                ) return new stealth_t                ( name, this, options_str );
  if ( name == "shiv"                   ) return new shiv_t                   ( name, this, options_str );
  if ( name == "thistle_tea"            ) return new thistle_tea_t            ( name, this, options_str );
  if ( name == "vanish"                 ) return new vanish_t                 ( name, this, options_str );
  if ( name == "cancel_autoattack"      ) return new cancel_autoattack_t      ( this, options_str );
  if ( name == "swap_weapon"            ) return new weapon_swap_t            ( this, options_str );

  return player_t::create_action( name, options_str );
}

// rogue_t::create_expression ===============================================

std::unique_ptr<expr_t> rogue_t::create_action_expression( action_t& action, std::string_view name_str )
{
  auto split = util::string_split<util::string_view>( name_str, "." );

  if ( util::str_compare_ci( name_str, "poisoned" ) )
  {
    return make_fn_expr( name_str, [ this, &action ]() {
      rogue_td_t* tdata = get_target_data( action.get_expression_target() );
      return tdata->is_lethal_poisoned();
    } );
  }
  else if ( util::str_compare_ci( name_str, "poison_remains" ) )
  {
    return make_fn_expr( name_str, [ this, &action ]() {
      rogue_td_t* tdata = get_target_data( action.get_expression_target() );
      return tdata->lethal_poison_remains();
    } );
  }
  else if ( util::str_compare_ci( name_str, "bleeds" ) )
  {
    return make_fn_expr( name_str, [ this, &action ]() {
      rogue_td_t* tdata = get_target_data( action.get_expression_target() );
      return tdata->total_bleeds();
    } );
  }
  else if ( util::str_compare_ci( name_str, "poisons" ) )
  {
    return make_fn_expr( name_str, [ this, &action ]() {
      rogue_td_t* tdata = get_target_data( action.get_expression_target() );
      return tdata->total_poisons();
    } );
  }
  // exsanguinated.(garrote|internal_bleeding|rupture)
  else if ( split.size() == 2 && util::str_compare_ci( split[ 0 ], "exsanguinated" ) &&
            ( util::str_compare_ci( split[ 1 ], "garrote" ) ||
              util::str_compare_ci( split[ 1 ], "internal_bleeding" ) ||
              util::str_compare_ci( split[ 1 ], "rupture" ) ) )
  {
    action_t* dot_action = find_action( split[ 1 ] );
    if ( !dot_action )
    {
      return expr_t::create_constant( "exsanguinated_expr", 0 );
    }

    return make_fn_expr( name_str, [ &action, dot_action ]() {
      dot_t* d = dot_action->get_dot( action.get_expression_target() );
      return d->is_ticking() && actions::rogue_attack_t::cast_state( d->state )->is_exsanguinated();
    } );
  }
  else if ( util::str_compare_ci( name_str, "used_for_danse" ) )
  {
    return make_fn_expr( name_str, [ this, &action ]() {
      return range::contains( danse_macabre_tracker, action.data().id() );
    } );
  }
  else if ( split[ 0 ] == "buff" && split[ 1 ] == "envenom" && split[ 2 ] == "remains" && split.size() == 4 )
  {
    size_t buff_idx = as<size_t>( util::to_int( split[ 3 ] ) );
    return make_fn_expr( name_str, [ this, buff_idx ]() {
      if ( buffs.envenom->expiration.size() < buff_idx )
        return 0_s;
      else
        return buffs.envenom->expiration[ buff_idx - 1 ]->occurs() - sim->current_time();
    } );
  }

  return player_t::create_action_expression( action, name_str );
}

std::unique_ptr<expr_t> rogue_t::create_expression( util::string_view name_str )
{
  auto split = util::string_split<util::string_view>( name_str, "." );

  // BracketSim legacy (11 Nov 2026): legacy_conduit.<id> as mage_t's - 1 when that Shadowlands conduit is socketed, so a
  // rotation line changes only for a character wearing it (Well-Placed Steel, 238).
  if ( split.size() == 2 && util::str_compare_ci( split[ 0 ], "legacy_conduit" ) )
    return expr_t::create_constant( name_str, legacy_conduits.has( util::to_unsigned( split[ 1 ] ) ) ? 1.0 : 0.0 );

  if ( split[ 0 ] == "combo_points" )
  {
    if ( split.size() == 1 )
    {
      return make_fn_expr( name_str, [ this ] { return this->current_cp( true ); } );
    }

    if(split.size() == 2 && split[1] == "deficit" )
    {
      return make_fn_expr( name_str, [ this ] { 
        return resources.max[ RESOURCE_COMBO_POINT ] - this->current_cp( true ); } );
    }
  }
  else if ( name_str == "effective_combo_points" )
  {
    return make_fn_expr( name_str, [ this ]() { return current_effective_cp( true, true ); } );
  }
  else if ( util::str_compare_ci( name_str, "cp_max_spend" ) )
  {
    return make_mem_fn_expr( name_str, *this, &rogue_t::consume_cp_max );
  }
  else if ( util::str_compare_ci( name_str, "improved_garrote_remains" ) )
  {
    if ( !talent.assassination.improved_garrote->ok() )
      return expr_t::create_constant( name_str, 0 );

    return make_fn_expr( name_str, [this]() {
      timespan_t remains;
      if ( buffs.improved_garrote_aura->check() )
      {
        timespan_t nominal_duration = buffs.improved_garrote->base_buff_duration;
        timespan_t gcd_remains = timespan_t::from_seconds( std::max( ( gcd_ready - sim->current_time() ).total_seconds(), 0.0 ) );
        remains = gcd_remains + nominal_duration;
      }
      remains = std::max( { remains, buffs.improved_garrote->remains() } );
      return remains;
    } );
  }
  else if ( util::str_compare_ci( name_str, "poisoned_bleeds" ) )
  {
    return make_fn_expr( name_str, [ this ]() {
      int poisoned_bleeds = 0;
      for ( auto p : sim->target_non_sleeping_list )
      {
        rogue_td_t* tdata = get_target_data( p );
        if ( tdata->is_lethal_poisoned() )
        {
          poisoned_bleeds += tdata->dots.garrote->is_ticking() + tdata->dots.rupture->is_ticking();
        }
      }
      return poisoned_bleeds;
    } );
  }
  else if ( util::str_compare_ci( split[ 0 ], "rtb_buffs" ) )
  {
    if ( !spec.roll_the_bones->ok() )
      return expr_t::create_constant( name_str, 0 );

    buffs::roll_the_bones_t* primary = static_cast<buffs::roll_the_bones_t*>( buffs.roll_the_bones );
    return make_fn_expr( name_str, [ primary ]() {
      return primary->check_value();
    } );
  }
  else if ( util::str_compare_ci(name_str, "priority_rotation") )
  {
    return expr_t::create_constant( name_str, options.priority_rotation );
  }

  // Split expressions

  // stealthed.(rogue|mantle|basic|all)
  // rogue: all rogue abilities are checked (stealth, vanish, shadow_dance, subterfuge)
  // mantle: all abilities that maintain Mantle of the Master Assassin aura are checked (stealth, vanish)
  // all: all abilities that allow stealth are checked (rogue + shadowmeld)
  if ( split.size() == 2 && util::str_compare_ci( split[ 0 ], "stealthed" ) )
  {
    if ( util::str_compare_ci( split[ 1 ], "rogue" ) )
    {
      return make_fn_expr( split[ 0 ], [ this ]() {
        return stealthed( STEALTH_BASIC | STEALTH_ROGUE );
      } );
    }
    else if ( util::str_compare_ci( split[ 1 ], "mantle" ) || util::str_compare_ci( split[ 1 ], "basic" ) )
    {
      return make_fn_expr( split[ 0 ], [ this ]() {
        return stealthed( STEALTH_BASIC );
      } );
    }
    else if ( util::str_compare_ci( split[ 1 ], "improved_garrote" ) )
    {
      if ( !talent.assassination.improved_garrote->ok() )
        return expr_t::create_constant( name_str, false );

      return make_fn_expr( split[ 0 ], [this]() {
        return stealthed( STEALTH_IMPROVED_GARROTE );
      } );
    }
    else if ( util::str_compare_ci( split[ 1 ], "all" ) )
    {
      return make_fn_expr( split[ 0 ], [ this ]() {
        return stealthed();
      } );
    }
  }
  // time_to_sht.(1|2|3|4)
  // time_to_sht.(1|2|3|4).plus
  // x: returns time until we will do the xth attack since last ShT proc.
  // plus: denotes to return the timer for the next swing if we are past that counter
  if ( split[ 0 ] == "time_to_sht" )
  {
    unsigned attack_x = split.size() > 1 ? util::to_unsigned( split[ 1 ] ) : 4;
    bool plus = split.size() > 2 ? split[ 2 ] == "plus" : false;
    
    return make_fn_expr( split[ 0 ], [ this, attack_x, plus ]() {
      timespan_t return_value = timespan_t::from_seconds( 0.0 );

      if ( main_hand_attack && ( attack_x > shadow_techniques_counter || plus ) && attack_x <= 4 )
      {
        unsigned remaining_aa;
        if ( attack_x <= shadow_techniques_counter && plus )
        {
          remaining_aa = 1;
          sim->print_debug( "{} time_to_sht: attack_x = {}+, count at {}, returning next", *this, attack_x, shadow_techniques_counter );
        }
        else
        {
          remaining_aa = attack_x - shadow_techniques_counter;
          sim->print_debug( "{} time_to_sht: attack_x = {}, remaining_aa = {}", *this, attack_x, remaining_aa );
        }
        
        timespan_t mh_swing_time = main_hand_attack->execute_time();
        timespan_t mh_next_swing = timespan_t::from_seconds( 0.0 );
        if ( main_hand_attack->execute_event == nullptr )
        {
          mh_next_swing = mh_swing_time;
        }
        else
        {
          mh_next_swing = main_hand_attack->execute_event->remains();
        }
        sim->print_debug( "{} time_to_sht: MH swing_time: {}, next_swing in: {}", *this, mh_swing_time, mh_next_swing );

        timespan_t oh_swing_time = timespan_t::from_seconds( 0.0 );
        timespan_t oh_next_swing = timespan_t::from_seconds( 0.0 );
        if ( off_hand_attack )
        {
          oh_swing_time = off_hand_attack->execute_time();
          if ( off_hand_attack->execute_event == nullptr )
          {
            oh_next_swing = oh_swing_time;
          }
          else
          {
            oh_next_swing = off_hand_attack->execute_event->remains();
          }
          sim->print_debug( "{} time_to_sht: OH swing_time: {}, next_swing in: {}", *this, oh_swing_time, oh_next_swing );
        }
        else
        {
          sim->print_debug( "{} time_to_sht: OH attack not found, using only MH timers", *this );
        }

        // Store upcoming attack timers and sort
        std::vector<timespan_t> attacks;
        attacks.reserve( 2 * remaining_aa );
        for ( size_t i = 0; i < remaining_aa; i++ )
        {
          attacks.push_back( mh_next_swing + i * mh_swing_time );
          if ( off_hand_attack )
            attacks.push_back( oh_next_swing + i * oh_swing_time );
        }
        range::sort( attacks );

        // Add player reaction time to the predicted value as players still need to react to the swing and proc
        timespan_t total_reaction_time = this->total_reaction_time();
        return_value = attacks.at( remaining_aa - 1 ) + total_reaction_time;
      }
      else if ( main_hand_attack == nullptr )
      {
        return_value = timespan_t::from_seconds( 0.0 );
        sim->print_debug( "{} time_to_sht: MH attack is required but was not found", *this );
      }
      else if ( attack_x > 4 )
      {
        return_value = timespan_t::from_seconds( 0.0 );
        sim->print_debug( "{} time_to_sht: Invalid value {} for attack_x (must be 4 or less)", *this, attack_x );
      }
      else
      {
        return_value = timespan_t::from_seconds( 0.0 );
        sim->print_debug( "{} time_to_sht: attack_x value {} is not greater than shadow techniques count {}", *this, attack_x, shadow_techniques_counter );
      }
      sim->print_debug( "{} time_to_sht: return value is: {}", *this, return_value );
      return return_value;
    } );
  }

  return player_t::create_expression( name_str );
}

std::unique_ptr<expr_t> rogue_t::create_resource_expression( util::string_view name_str )
{
  auto splits = util::string_split<util::string_view>( name_str, "." );
  if ( splits.empty() )
    return nullptr;

  resource_e r = util::parse_resource_type( splits[ 0 ] );
  if ( r == RESOURCE_ENERGY )
  {
    // Custom Rogue Energy Deficit
    // Ignores temporary energy max when calculating the current deficit
    if ( splits.size() == 2 && ( splits[ 1 ] == "base_deficit" ) )
    {
      return make_fn_expr( name_str, [this] {
        return std::max( resources.max[ RESOURCE_ENERGY ] -
                         resources.current[ RESOURCE_ENERGY ] -
                         resources.temporary[ RESOURCE_ENERGY ], 0.0 );
      } );
    }
    // Custom Rogue Energy Regen Functions
    // Optionally handles things that are outside of the normal resource_regen_per_second flow
    if ( splits.size() == 2 && ( splits[ 1 ] == "regen" || splits[ 1 ] == "regen_combined" ||
                                 splits[ 1 ] == "time_to_max" || splits[ 1 ] == "time_to_max_combined" || 
                                 splits[ 1 ] == "base_time_to_max" || splits[ 1 ] == "base_time_to_max_combined" ) )
    {
      const bool regen = util::str_prefix_ci( splits[ 1 ], "regen" );
      const bool combined = util::str_in_str_ci( splits[ 1 ], "_combined" );
      const bool base_max = util::str_prefix_ci( splits[ 1 ], "base" );

      return make_fn_expr( name_str, [ this, regen, combined, base_max] {
        double energy_deficit = resources.max[ RESOURCE_ENERGY ] - resources.current[ RESOURCE_ENERGY ];
        double energy_regen_per_second = resource_regen_per_second( RESOURCE_ENERGY );

        if ( base_max )
        {
          energy_deficit = std::max( energy_deficit - resources.temporary[ RESOURCE_ENERGY ], 0.0 );
        }

        if ( buffs.adrenaline_rush->check() )
        {
          energy_regen_per_second *= 1.0 + buffs.adrenaline_rush->data().effectN( 1 ).percent();
        }

        if ( buffs.blade_rush->check() )
        {
          energy_regen_per_second += ( buffs.blade_rush->data().effectN( 1 ).base_value() / buffs.blade_rush->buff_period.total_seconds() );
        }

        // Combined non-traditional or inconsistent regen sources
        if ( combined )
        {
          if ( specialization() == ROGUE_ASSASSINATION )
          {
            double poisoned_bleeds = 0;
            int lethal_poisons = 0;
            for ( auto p : sim->target_non_sleeping_list )
            {
              rogue_td_t* tdata = get_target_data( p );
              if ( tdata->is_lethal_poisoned() )
              {
                lethal_poisons++;
                auto bleeds = { tdata->dots.garrote, tdata->dots.rupture };
                for ( auto bleed : bleeds )
                {
                  if ( bleed && bleed->is_ticking() )
                  {
                    // Multiply Venomous Wounds contribution by the Exsanguinated rate multiplier
                    poisoned_bleeds += ( 1.0 * cast_attack( bleed->current_action )->cast_state( bleed->state )->get_exsanguinated_rate() );
                  }
                }
              }
            }

            // Venomous Wounds
            const double dot_tick_rate = 2.0 * composite_spell_haste();
            energy_regen_per_second += ( poisoned_bleeds * talent.assassination.venomous_wounds->effectN( 2 ).base_value() ) / dot_tick_rate;

            // Dashing Scoundrel -- Estimate ~90% Envenom uptime for energy regen approximation
            if ( spec.dashing_scoundrel_gain > 0.0 )
            {
              energy_regen_per_second += ( 0.9 * lethal_poisons * active.lethal_poison->composite_crit_chance() * spec.dashing_scoundrel_gain ) / dot_tick_rate;
            }
          }
        }

        // TODO - Add support for Master of Shadows, and potentially also estimated Combat Potency, ShT etc.
        //        Also consider if buffs such as Adrenaline Rush should be prorated based on duration for time_to_max

        return regen ? energy_regen_per_second : energy_deficit / energy_regen_per_second;
      } );
    }
  }

  return player_t::create_resource_expression( name_str );
}

// rogue_t::init_base =======================================================

void rogue_t::init_base_stats()
{
  if ( base.distance < 1 )
    base.distance = 5;

  base.attack_power_per_strength = 0.0;
  base.attack_power_per_agility  = 1.0;
  base.spell_power_per_intellect = 1.0;

  player_t::init_base_stats();

  base_gcd = timespan_t::from_seconds( 1.0 );
  min_gcd  = timespan_t::from_seconds( 1.0 );

  if ( options.rogue_ready_trigger )
  {
    ready_type = READY_TRIGGER;
    rogue_ready_trigger_threshold = ( specialization() == ROGUE_OUTLAW ) ? 20 : 25;
  }
}

// rogue_t::init_spells =====================================================

void rogue_t::init_spells()
{
  player_t::init_spells();

  auto has_bonus_id = [ this ]( int bonus_id )
  {
    return range::any_of( items, [ bonus_id ]( const item_t& item )
    { return range::contains( item.parsed.bonus_id, bonus_id ); } );
  };

  legendary.master_assassins_mark = options.legacy_shadowlands_enabled && has_bonus_id( 7111 );
  legendary.tiny_toxic_blade = options.legacy_shadowlands_enabled && has_bonus_id( 7112 );
  legendary.essence_of_bloodfang = options.legacy_shadowlands_enabled && has_bonus_id( 7113 );

  // BracketSim legacy compatibility: Shadowlands covenant abilities.
  auto covenant = [ this ]( std::string_view name, unsigned id ) {
    return ( options.legacy_shadowlands_enabled &&
             util::str_compare_ci( legacy_covenant.chosen, name ) )
               ? find_spell( id )
               : spell_data_t::not_found();
  };

  legacy_covenant.echoing_reprimand       = covenant( "kyrian", 323547 );
  legacy_covenant.flagellation            = covenant( "venthyr", 323654 );
  legacy_covenant.serrated_bone_spike     = covenant( "necrolord", 328547 );
  legacy_covenant.sepsis                  = covenant( "night_fae", 328305 );

  // BracketSim legacy compatibility: turn the id:rank option string into
  // ranks. Without this the option parses as a string and is then silently
  // ignored - has() returns false for everything and the conduits do nothing.
  legacy_conduits.parse();
  legacy_conduits.drop_talent_duplicates( [ this ]( util::string_view n ) { return legacy_talent_taken( n ); } );

  // BracketSim legacy compatibility: report the covenant abilities this
  // actor can cast, so player_t::init_actions() can put them into the
  // rotation. SimulationCraft's own action lists never press them.
  if ( legacy_covenant.echoing_reprimand->ok() )
    legacy_apl_actions.emplace_back( "echoing_reprimand" );
  if ( legacy_covenant.flagellation->ok() )
    legacy_apl_actions.emplace_back( "flagellation" );
  if ( legacy_covenant.serrated_bone_spike->ok() )
    legacy_apl_actions.emplace_back( "serrated_bone_spike" );
  if ( legacy_covenant.sepsis->ok() )
    legacy_apl_actions.emplace_back( "sepsis" );
  legacy_covenant.flagellation_lash       =
      legacy_covenant.flagellation->ok() ? find_spell( 345316 ) : spell_data_t::not_found();
  legacy_covenant.serrated_bone_spike_dot =
      legacy_covenant.serrated_bone_spike->ok() ? find_spell( 324073 ) : spell_data_t::not_found();
  legacy_covenant.sepsis_burst            =
      legacy_covenant.sepsis->ok() ? find_spell( 328306 ) : spell_data_t::not_found();
  legendary.invigorating_shadowdust = options.legacy_shadowlands_enabled && has_bonus_id( 7114 );
  // BracketSim legacy compatibility: Battle for Azeroth Azerite traits.
  azerite.double_dose          = find_azerite_spell( "Double Dose" );
  azerite.echoing_blades       = find_azerite_spell( "Echoing Blades" );
  azerite.nothing_personal     = find_azerite_spell( "Nothing Personal" );
  azerite.scent_of_blood       = find_azerite_spell( "Scent of Blood" );
  azerite.shrouded_suffocation = find_azerite_spell( "Shrouded Suffocation" );
  azerite.twist_the_knife      = find_azerite_spell( "Twist the Knife" );
  azerite.ace_up_your_sleeve   = find_azerite_spell( "Ace Up Your Sleeve" );
  azerite.brigands_blitz       = find_azerite_spell( "Brigand's Blitz" );
  azerite.deadshot             = find_azerite_spell( "Deadshot" );
  azerite.keep_your_wits_about_you = find_azerite_spell( "Keep Your Wits About You" );
  azerite.paradise_lost        = find_azerite_spell( "Paradise Lost" );
  azerite.snake_eyes           = find_azerite_spell( "Snake Eyes" );
  azerite.blade_in_the_shadows = find_azerite_spell( "Blade In The Shadows" );
  azerite.inevitability        = find_azerite_spell( "Inevitability" );
  azerite.nights_vengeance     = find_azerite_spell( "Night's Vengeance" );
  azerite.perforate            = find_azerite_spell( "Perforate" );
  azerite.replicating_shadows  = find_azerite_spell( "Replicating Shadows" );
  azerite.the_first_dance      = find_azerite_spell( "The First Dance" );

  legendary.zoldyck_insignia = options.legacy_shadowlands_enabled && has_bonus_id( 7117 );
  // BracketSim legacy compatibility: Unity (bonus 8127), the 9.2 legendary whose
  // effect is whichever covenant legendary matches the covenant you are in. A
  // real Unity item carries 8127 and NOT the legendary's own bonus id, so a
  // power keyed only off its own id misses every Unity wearer. Both routes are
  // checked here, and Unity opens only the one door its covenant names.
  auto legacy_unity = [ & ]( int bonus_id, std::string_view covenant_name )
  {
    return options.legacy_shadowlands_enabled &&
           ( has_bonus_id( bonus_id ) ||
             ( legacy_bonus_worn( 8127 ) &&
               util::str_compare_ci( legacy_covenant.chosen, covenant_name ) ) );
  };

  legendary.obedience        = legacy_unity( 7572, "venthyr" );
  // 11 Nov 2026: Toxic Onslaught is the Night Fae covenant legendary, so Unity opens it too (it read only its own id).
  legendary.toxic_onslaught  = legacy_unity( 7478, "night_fae" );
  legendary.deathspike       = legacy_unity( 7573, "necrolord" );
  legendary.duskwalkers_patch = options.legacy_shadowlands_enabled && has_bonus_id( 7118 );
  legendary.greenskins_wickers = options.legacy_shadowlands_enabled && has_bonus_id( 7119 );
  legendary.guile_charm = options.legacy_shadowlands_enabled && has_bonus_id( 7120 );
  legendary.celerity = options.legacy_shadowlands_enabled && has_bonus_id( 7121 );
  legendary.concealed_blunderbuss = options.legacy_shadowlands_enabled && has_bonus_id( 7122 );

  legendary.akaaris_soul_fragment = options.legacy_shadowlands_enabled && has_bonus_id( 7124 );
  legendary.dashing_scoundrel     = options.legacy_shadowlands_enabled && has_bonus_id( 7115 );
  legendary.deathly_shadows       = options.legacy_shadowlands_enabled && has_bonus_id( 7126 );
  legendary.doomblade             = options.legacy_shadowlands_enabled && has_bonus_id( 7116 );
  legendary.finality              = options.legacy_shadowlands_enabled && has_bonus_id( 7123 );
  legendary.resounding_clarity    = legacy_unity( 7577, "kyrian" );
  // BracketSim legacy (11 Nov 2026): Deathly Shadows and Invigorating Shadowdust ride Vanish, which Outlaw only presses
  // with Hidden Opportunity (not reachable at 60), so both gave 0. Their wearers press it, as Shadowlands' Outlaw list
  // did: Deathly Shadows for Combo Points when the buff is down, Shadowdust on cooldown.
  if ( specialization() == ROGUE_OUTLAW && legendary.deathly_shadows )
    legacy_apl_actions.emplace_back( "vanish,if=!stealthed.all&buff.legacy_deathly_shadows.down&combo_points<=2" );
  else if ( specialization() == ROGUE_OUTLAW && legendary.invigorating_shadowdust )
    legacy_apl_actions.emplace_back( "vanish,if=!stealthed.all" );

  // Core Class Spells
  spell.ambush = find_class_spell( "Ambush" );
  spell.cheap_shot = find_class_spell( "Cheap Shot" );
  spell.crimson_vial = find_class_spell( "Crimson Vial" );
  spell.crippling_poison = find_class_spell( "Crippling Poison" );
  spell.detection = find_spell( 56814 ); // find_class_spell( "Detection" );
  spell.distract = find_class_spell( "Distract" );
  spell.instant_poison = find_class_spell( "Instant Poison" );
  spell.kick = find_class_spell( "Kick" );
  spell.kidney_shot = find_class_spell( "Kidney Shot" );
  spell.slice_and_dice = find_class_spell( "Slice and Dice" );
  spell.sprint = find_class_spell( "Sprint" );
  spell.stealth = find_class_spell( "Stealth" );
  spell.vanish = find_class_spell( "Vanish" );
  spell.wound_poison = find_class_spell( "Wound Poison" );
  spell.feint = find_class_spell( "Feint" );
  spell.sap = find_class_spell( "Sap" );

  // Class Passives
  spell.all_rogue = find_spell( 137034 );
  spell.cut_to_the_chase = find_specialization_spell( "Cut to the Chase");
  spell.fleet_footed = find_class_spell( "Fleet Footed" );

  // Assassination Spells
  spec.assassination_rogue = find_specialization_spell( "Assassination Rogue" );
  spec.envenom = find_specialization_spell( "Envenom" );
  spec.fan_of_knives = find_specialization_spell( "Fan of Knives" );
  spec.garrote = find_specialization_spell( "Garrote" );
  spec.mutilate = find_specialization_spell( "Mutilate" );
  spec.poisoned_knife = find_specialization_spell( "Poisoned Knife" );
  spec.rupture = find_specialization_spell( "Rupture" );

  // Outlaw Spells
  spec.outlaw_rogue = find_specialization_spell( "Outlaw Rogue" );
  spec.between_the_eyes = find_specialization_spell( "Between the Eyes" );
  spec.dispatch = find_specialization_spell( "Dispatch" );
  spec.pistol_shot = find_specialization_spell( "Pistol Shot" );
  spec.sinister_strike = find_specialization_spell( "Sinister Strike" );
  spec.roll_the_bones = find_specialization_spell("Roll the Bones");
  spec.restless_blades = find_specialization_spell( "Restless Blades" );
  spec.blade_flurry = find_specialization_spell( "Blade Flurry" );

  // Subtlety Spells
  spec.subtlety_rogue = find_specialization_spell( "Subtlety Rogue" );
  spec.backstab = find_specialization_spell( "Backstab" );
  spec.black_powder = find_specialization_spell( "Black Powder" );
  spec.eviscerate = find_class_spell( "Eviscerate" ); // Baseline spell for early leveling
  spec.secret_technique = find_specialization_spell( "Secret Technique" );
  spec.shadow_dance = find_specialization_spell( "Shadow Dance" );
  spec.shadow_techniques = find_specialization_spell( "Shadow Techniques" );
  spec.shadowstrike = find_specialization_spell( "Shadowstrike" );
  spec.shuriken_toss = find_specialization_spell( "Shuriken Toss" );
  spec.shuriken_storm = find_specialization_spell( "Shuriken Storm" );
  spec.shuriken_storm_rank_2 = find_rank_spell( "Shuriken Storm", "Rank 2", ROGUE_SUBTLETY );

  // Multi-Spec
  spec.shadowstep = find_specialization_spell( "Shadowstep" ); // Assassination + Subtlety

  // Masteries
  mastery.potent_assassin = find_mastery_spell( ROGUE_ASSASSINATION );
  mastery.main_gauche = find_mastery_spell( ROGUE_OUTLAW );
  mastery.main_gauche_attack = mastery.main_gauche->ok() ? find_spell( 86392 ) : spell_data_t::not_found();
  mastery.executioner = find_mastery_spell( ROGUE_SUBTLETY );

  // Class Talents
  talent.rogue.airborne_irritant = find_talent_spell( talent_tree::CLASS, "Airborne Irritant" );
  talent.rogue.alacrity = find_talent_spell( talent_tree::CLASS, "Alacrity" );
  talent.rogue.atrophic_poison = find_talent_spell( talent_tree::CLASS, "Atrophic Poison" );
  talent.rogue.blackjack = find_talent_spell( talent_tree::CLASS, "Blackjack" );
  talent.rogue.blind = find_talent_spell( talent_tree::CLASS, "Blind" );
  talent.rogue.cheat_death = find_talent_spell( talent_tree::CLASS, "Cheat Death" );
  talent.rogue.cloak_of_shadows = find_talent_spell( talent_tree::CLASS, "Cloak of Shadows" );
  talent.rogue.cold_blooded_killer = find_talent_spell( talent_tree::CLASS, "Cold Blooded Killer" );
  talent.rogue.danger_sense = find_talent_spell( talent_tree::CLASS, "Danger Sense" );
  talent.rogue.deadened_nerves = find_talent_spell( talent_tree::CLASS, "Deadened Nerves" );
  talent.rogue.deadly_precision = find_talent_spell( talent_tree::CLASS, "Deadly Precision" );
  talent.rogue.deep_cuts = find_talent_spell( talent_tree::CLASS, "Deep Cuts" );
  talent.rogue.deeper_stratagem = find_talent_spell( talent_tree::CLASS, "Deeper Stratagem" );
  talent.rogue.echoing_reprimand = find_talent_spell( talent_tree::CLASS, "Echoing Reprimand" );
  talent.rogue.elusiveness = find_talent_spell( talent_tree::CLASS, "Elusiveness" );
  talent.rogue.evasion = find_talent_spell( talent_tree::CLASS, "Evasion" );
  talent.rogue.featherfoot = find_talent_spell( talent_tree::CLASS, "Featherfoot" );
  talent.rogue.fleet_footed = find_talent_spell( talent_tree::CLASS, "Fleet Footed" );
  talent.rogue.forced_induction = find_talent_spell( talent_tree::CLASS, "Forced Induction" );
  talent.rogue.gouge = find_talent_spell( talent_tree::CLASS, "Gouge" );
  talent.rogue.graceful_guile = find_talent_spell( talent_tree::CLASS, "Graceful Guile" );
  talent.rogue.improved_ambush = find_talent_spell( talent_tree::CLASS, "Improved Ambush" );
  talent.rogue.improved_sprint = find_talent_spell( talent_tree::CLASS, "Improved Sprint" );
  talent.rogue.improved_wound_poison = find_talent_spell( talent_tree::CLASS, "Improved Wound Poison" );
  talent.rogue.iron_stomach = find_talent_spell( talent_tree::CLASS, "Iron Stomach" );
  talent.rogue.leeching_poison = find_talent_spell( talent_tree::CLASS, "Leeching Poison" );
  talent.rogue.lethality = find_talent_spell( talent_tree::CLASS, "Lethality" );
  talent.rogue.master_poisoner = find_talent_spell( talent_tree::CLASS, "Master Poisoner" );
  talent.rogue.nimble_fingers = find_talent_spell( talent_tree::CLASS, "Nimble Fingers" );
  talent.rogue.numbing_poison = find_talent_spell( talent_tree::CLASS, "Numbing Poison" );
  talent.rogue.quick_fingers = find_talent_spell( talent_tree::CLASS, "Quick Fingers" );
  talent.rogue.recuperator = find_talent_spell( talent_tree::CLASS, "Recuperator" );
  talent.rogue.shadowrunner = find_talent_spell( talent_tree::CLASS, "Shadowrunner" );
  talent.rogue.shiv = find_talent_spell( talent_tree::CLASS, "Shiv" );
  talent.rogue.soothing_darkness = find_talent_spell( talent_tree::CLASS, "Soothing Darkness" );
  talent.rogue.stillshroud = find_talent_spell( talent_tree::CLASS, "Stillshroud" );
  talent.rogue.subterfuge = find_talent_spell( talent_tree::CLASS, "Subterfuge" );
  talent.rogue.supercharger = find_talent_spell( talent_tree::CLASS, "Supercharger" );
  talent.rogue.superior_mixture = find_talent_spell( talent_tree::CLASS, "Superior Mixture" );
  talent.rogue.swift_slasher = find_talent_spell( talent_tree::CLASS, "Swift Slasher" );
  talent.rogue.thistle_tea_auto = find_talent_spell( talent_tree::CLASS, "Thistle Tea" );
  talent.rogue.thistle_tea_ability = find_talent_spell( talent_tree::CLASS, "Thistle Tea", 2U );
  talent.rogue.thrill_seeking = find_talent_spell( talent_tree::CLASS, "Thrill Seeking" );
  talent.rogue.tight_spender = find_talent_spell( talent_tree::CLASS, "Tight Spender" );
  talent.rogue.toxic_stiletto = find_talent_spell( talent_tree::CLASS, "Toxic Stiletto" );
  talent.rogue.tricks_of_the_trade = find_talent_spell( talent_tree::CLASS, "Tricks of the Trade" );
  talent.rogue.unbreakable_stride = find_talent_spell( talent_tree::CLASS, "Unbreakable Stride" );
  talent.rogue.vigor = find_talent_spell( talent_tree::CLASS, "Vigor" );
  talent.rogue.virulent_poisons = find_talent_spell( talent_tree::CLASS, "Virulent Poisons" );
  talent.rogue.without_a_trace = find_talent_spell( talent_tree::CLASS, "Without a Trace" );

  // Assassination Talents
  talent.assassination.amplifying_poison = find_talent_spell( talent_tree::SPECIALIZATION, "Amplifying Poison" );
  talent.assassination.avulsion = find_talent_spell( talent_tree::SPECIALIZATION, "Avulsion" );
  talent.assassination.blindside = find_talent_spell( talent_tree::SPECIALIZATION, "Blindside" );
  talent.assassination.bloody_mess = find_talent_spell( talent_tree::SPECIALIZATION, "Bloody Mess" );
  talent.assassination.canny_strikes = find_talent_spell( talent_tree::SPECIALIZATION, "Canny Strikes" );
  talent.assassination.caustic_spatter = find_talent_spell( talent_tree::SPECIALIZATION, "Caustic Spatter" );
  talent.assassination.crimson_tempest = find_talent_spell( talent_tree::SPECIALIZATION, "Crimson Tempest" );
  talent.assassination.dashing_scoundrel = find_talent_spell( talent_tree::SPECIALIZATION, "Dashing Scoundrel" );
  talent.assassination.deadly_poison = find_talent_spell( talent_tree::SPECIALIZATION, "Deadly Poison" );
  talent.assassination.deathmark = find_talent_spell( talent_tree::SPECIALIZATION, "Deathmark" );
  talent.assassination.doomblade = find_talent_spell( talent_tree::SPECIALIZATION, "Doomblade" );
  talent.assassination.dragon_tempered_blades = find_talent_spell( talent_tree::SPECIALIZATION, "Dragon-Tempered Blades" );
  talent.assassination.fatal_concoction = find_talent_spell( talent_tree::SPECIALIZATION, "Fatal Concoction" );
  talent.assassination.finish_the_job = find_talent_spell( talent_tree::SPECIALIZATION, "Finish the Job" );
  talent.assassination.flying_daggers = find_talent_spell( talent_tree::SPECIALIZATION, "Flying Daggers" );
  talent.assassination.improved_garrote = find_talent_spell( talent_tree::SPECIALIZATION, "Improved Garrote" );
  talent.assassination.improved_poisons = find_talent_spell( talent_tree::SPECIALIZATION, "Improved Poisons" );
  talent.assassination.inspiring_strike = find_talent_spell( talent_tree::SPECIALIZATION, "Inspiring Strike" );
  talent.assassination.intent_to_kill = find_talent_spell( talent_tree::SPECIALIZATION, "Intent to Kill" );
  talent.assassination.internal_bleeding = find_talent_spell( talent_tree::SPECIALIZATION, "Internal Bleeding" );
  talent.assassination.iron_wire = find_talent_spell( talent_tree::SPECIALIZATION, "Iron Wire" );
  talent.assassination.kingsbane = find_talent_spell( talent_tree::SPECIALIZATION, "Kingsbane" );
  talent.assassination.lethal_dose = find_talent_spell( talent_tree::SPECIALIZATION, "Lethal Dose" );
  talent.assassination.motivated_murderer = find_talent_spell( talent_tree::SPECIALIZATION, "Motivated Murderer" );
  talent.assassination.negotiable_contract = find_talent_spell( talent_tree::SPECIALIZATION, "Negotiable Contract" );
  talent.assassination.path_of_blood = find_talent_spell( talent_tree::SPECIALIZATION, "Path of Blood" );
  talent.assassination.poison_bomb = find_talent_spell( talent_tree::SPECIALIZATION, "Poison Bomb" );
  talent.assassination.poisoners_drive = find_talent_spell( talent_tree::SPECIALIZATION, "Poisoner's Drive" );
  talent.assassination.rapid_injection = find_talent_spell( talent_tree::SPECIALIZATION, "Rapid Injection" );
  talent.assassination.razor_wire = find_talent_spell( talent_tree::SPECIALIZATION, "Razor Wire" );
  talent.assassination.regicides_reward = find_talent_spell( talent_tree::SPECIALIZATION, "Regicide's Reward" );
  talent.assassination.sanguine_stratagem = find_talent_spell( talent_tree::SPECIALIZATION, "Sanguine Stratagem" );
  talent.assassination.scent_of_blood = find_talent_spell( talent_tree::SPECIALIZATION, "Scent of Blood" );
  talent.assassination.seal_fate = find_talent_spell( talent_tree::SPECIALIZATION, "Seal Fate" );
  talent.assassination.secondary_poisoning = find_talent_spell( talent_tree::SPECIALIZATION, "Secondary Poisoning" );
  talent.assassination.shrouded_suffocation = find_talent_spell( talent_tree::SPECIALIZATION, "Shrouded Suffocation" );
  talent.assassination.sudden_demise = find_talent_spell( talent_tree::SPECIALIZATION, "Sudden Demise" );
  talent.assassination.systemic_failure = find_talent_spell( talent_tree::SPECIALIZATION, "Systemic Failure" );
  talent.assassination.thrown_precision = find_talent_spell( talent_tree::SPECIALIZATION, "Thrown Precision" );
  talent.assassination.unstable_toxin = find_talent_spell( talent_tree::SPECIALIZATION, "Unstable Toxin" );
  talent.assassination.venomous_wounds = find_talent_spell( talent_tree::SPECIALIZATION, "Venomous Wounds" );
  talent.assassination.zoldyck_recipe = find_talent_spell( talent_tree::SPECIALIZATION, "Zoldyck Recipe" );

  talent.assassination.implacable_1 = find_talent_spell( talent_tree::SPECIALIZATION, 1265385 );
  talent.assassination.implacable_2 = find_talent_spell( talent_tree::SPECIALIZATION, 1265386 );
  talent.assassination.implacable_3 = find_talent_spell( talent_tree::SPECIALIZATION, 1265387 );

  // Outlaw Talents
  talent.outlaw.ace_up_your_sleeve = find_talent_spell( talent_tree::SPECIALIZATION, "Ace Up Your Sleeve" );
  talent.outlaw.acrobatic_strikes = find_talent_spell( talent_tree::SPECIALIZATION, "Acrobatic Strikes" );
  talent.outlaw.adrenaline_rush = find_talent_spell( talent_tree::SPECIALIZATION, "Adrenaline Rush" );
  talent.outlaw.audacity = find_talent_spell( talent_tree::SPECIALIZATION, "Audacity" );
  talent.outlaw.better_lucky_than_good = find_talent_spell( talent_tree::SPECIALIZATION, "Better Lucky Than Good" );
  talent.outlaw.blade_rush = find_talent_spell( talent_tree::SPECIALIZATION, "Blade Rush" );
  talent.outlaw.blinding_powder = find_talent_spell( talent_tree::SPECIALIZATION, "Blinding Powder" );
  talent.outlaw.combat_potency = find_talent_spell( talent_tree::SPECIALIZATION, "Combat Potency" );
  talent.outlaw.combat_stamina = find_talent_spell( talent_tree::SPECIALIZATION, "Combat Stamina" );
  talent.outlaw.crescendo_of_violence = find_talent_spell( talent_tree::SPECIALIZATION, "Crescendo of Violence" );
  talent.outlaw.dancing_steel = find_talent_spell( talent_tree::SPECIALIZATION, "Dancing Steel" );
  talent.outlaw.deadly_pursuit = find_talent_spell( talent_tree::SPECIALIZATION, "Deadly Pursuit" );
  talent.outlaw.deft_maneuvers = find_talent_spell( talent_tree::SPECIALIZATION, "Deft Maneuvers" );
  talent.outlaw.devious_stratagem = find_talent_spell( talent_tree::SPECIALIZATION, "Devious Stratagem" );
  talent.outlaw.dragon_bone_dice = find_talent_spell( talent_tree::SPECIALIZATION, "Dragon-Bone Dice" );
  talent.outlaw.expert_duelist = find_talent_spell( talent_tree::SPECIALIZATION, "Expert Duelist" );
  talent.outlaw.fan_the_hammer = find_talent_spell( talent_tree::SPECIALIZATION, "Fan the Hammer" );
  talent.outlaw.fast_action = find_talent_spell( talent_tree::SPECIALIZATION, "Fast Action" );
  talent.outlaw.fatal_flourish = find_talent_spell( talent_tree::SPECIALIZATION, "Fatal Flourish" );
  talent.outlaw.find_an_opening = find_talent_spell( talent_tree::SPECIALIZATION, "Find an Opening" );
  talent.outlaw.flickering_steel = find_talent_spell( talent_tree::SPECIALIZATION, "Flickering Steel" );
  talent.outlaw.heavy_hitter = find_talent_spell( talent_tree::SPECIALIZATION, "Heavy Hitter" );
  talent.outlaw.heightened_rush = find_talent_spell( talent_tree::SPECIALIZATION, "Heightened Rush" );
  talent.outlaw.hidden_opportunity = find_talent_spell( talent_tree::SPECIALIZATION, "Hidden Opportunity" );
  talent.outlaw.hit_and_run = find_talent_spell( talent_tree::SPECIALIZATION, "Hit and Run" );
  talent.outlaw.improved_adrenaline_rush = find_talent_spell( talent_tree::SPECIALIZATION, "Improved Adrenaline Rush" );
  talent.outlaw.improved_between_the_eyes = find_talent_spell( talent_tree::SPECIALIZATION, "Improved Between the Eyes" );
  talent.outlaw.keep_it_rolling = find_talent_spell( talent_tree::SPECIALIZATION, "Keep it Rolling" );
  talent.outlaw.killing_spree = find_talent_spell( talent_tree::SPECIALIZATION, "Killing Spree" );
  talent.outlaw.loaded_dice = find_talent_spell( talent_tree::SPECIALIZATION, "Loaded Dice" );
  talent.outlaw.menacing_rush = find_talent_spell( talent_tree::SPECIALIZATION, "Menacing Rush" );
  talent.outlaw.opportunity = find_talent_spell( talent_tree::SPECIALIZATION, "Opportunity" );
  talent.outlaw.precise_cuts = find_talent_spell( talent_tree::SPECIALIZATION, "Precise Cuts" );
  talent.outlaw.precision_shot = find_talent_spell( talent_tree::SPECIALIZATION, "Precision Shot" );
  talent.outlaw.preparation = find_talent_spell( talent_tree::SPECIALIZATION, "Preparation" );
  talent.outlaw.quick_draw = find_talent_spell( talent_tree::SPECIALIZATION, "Quick Draw" );
  talent.outlaw.retractable_hook = find_talent_spell( talent_tree::SPECIALIZATION, "Retractable Hook" );
  talent.outlaw.ruthlessness = find_talent_spell( talent_tree::SPECIALIZATION, "Ruthlessness" );
  talent.outlaw.sleight_of_hand = find_talent_spell( talent_tree::SPECIALIZATION, "Sleight of Hand" );
  talent.outlaw.summarily_dispatched = find_talent_spell( talent_tree::SPECIALIZATION, "Summarily Dispatched" );
  talent.outlaw.thiefs_versatility = find_talent_spell( talent_tree::SPECIALIZATION, "Thief's Versatility" );
  talent.outlaw.zero_in = find_talent_spell( talent_tree::SPECIALIZATION, "Zero In" );

  talent.outlaw.gravedigger_1 = find_talent_spell( talent_tree::SPECIALIZATION, 1265861 );
  talent.outlaw.gravedigger_2 = find_talent_spell( talent_tree::SPECIALIZATION, 1265862 );
  talent.outlaw.gravedigger_3 = find_talent_spell( talent_tree::SPECIALIZATION, 1265863 );

  // Subtlety Talents
  talent.subtlety.cloaked_in_shadow = find_talent_spell( talent_tree::SPECIALIZATION, "Cloaked in Shadow" );
  talent.subtlety.danse_macabre = find_talent_spell( talent_tree::SPECIALIZATION, "Danse Macabre" );
  talent.subtlety.dark_brew = find_talent_spell( talent_tree::SPECIALIZATION, "Dark Brew" );
  talent.subtlety.dark_shadow = find_talent_spell( talent_tree::SPECIALIZATION, "Dark Shadow" );
  talent.subtlety.death_perception = find_talent_spell( talent_tree::SPECIALIZATION, "Death Perception" );
  talent.subtlety.deepening_shadows = find_talent_spell( talent_tree::SPECIALIZATION, "Deepening Shadows" );
  talent.subtlety.deeper_daggers = find_talent_spell( talent_tree::SPECIALIZATION, "Deeper Daggers" );
  talent.subtlety.double_dance = find_talent_spell( talent_tree::SPECIALIZATION, "Double Dance" );
  talent.subtlety.ephemeral_bond = find_talent_spell( talent_tree::SPECIALIZATION, "Ephemeral Bonds" );
  talent.subtlety.exhilarating_execution = find_talent_spell( talent_tree::SPECIALIZATION, "Exhilarating Execution" );
  talent.subtlety.fade_to_nothing = find_talent_spell( talent_tree::SPECIALIZATION, "Fade to Nothing" );
  talent.subtlety.finality = find_talent_spell( talent_tree::SPECIALIZATION, "Finality" );
  talent.subtlety.find_weakness = find_talent_spell( talent_tree::SPECIALIZATION, "Find Weakness" );
  talent.subtlety.gloomblade = find_talent_spell( talent_tree::SPECIALIZATION, "Gloomblade" );
  talent.subtlety.goremaws_bite = find_talent_spell( talent_tree::SPECIALIZATION, "Goremaw's Bite" );
  talent.subtlety.improved_backstab = find_talent_spell( talent_tree::SPECIALIZATION, "Improved Backstab" );
  talent.subtlety.improved_secret_technique = find_talent_spell( talent_tree::SPECIALIZATION, "Improved Secret Technique" );
  talent.subtlety.improved_shuriken_storm = find_talent_spell( talent_tree::SPECIALIZATION, "Improved Shuriken Storm" );
  talent.subtlety.lingering_shadow = find_talent_spell( talent_tree::SPECIALIZATION, "Lingering Shadow" );
  talent.subtlety.master_of_shadows = find_talent_spell( talent_tree::SPECIALIZATION, "Master of Shadows" );
  talent.subtlety.night_terrors = find_talent_spell( talent_tree::SPECIALIZATION, "Night Terrors" );
  talent.subtlety.perforated_veins = find_talent_spell( talent_tree::SPECIALIZATION, "Perforated Veins" );
  talent.subtlety.planned_execution = find_talent_spell( talent_tree::SPECIALIZATION, "Planned Execution" );
  talent.subtlety.potent_powder = find_talent_spell( talent_tree::SPECIALIZATION, "Potent Powder" );
  talent.subtlety.premeditation = find_talent_spell( talent_tree::SPECIALIZATION, "Premeditation" );
  talent.subtlety.quick_decisions = find_talent_spell( talent_tree::SPECIALIZATION, "Quick Decisions" );
  talent.subtlety.relentless_strikes = find_talent_spell( talent_tree::SPECIALIZATION, "Relentless Strikes" );
  talent.subtlety.replicating_shadows = find_talent_spell( talent_tree::SPECIALIZATION, "Replicating Shadows" );
  talent.subtlety.secret_stratagem = find_talent_spell( talent_tree::SPECIALIZATION, "Secret Stratagem" );
  talent.subtlety.shadow_blades = find_talent_spell( talent_tree::SPECIALIZATION, "Shadow Blades" );
  talent.subtlety.shadow_focus = find_talent_spell( talent_tree::SPECIALIZATION, "Shadow Focus" );
  talent.subtlety.shadowcraft = find_talent_spell( talent_tree::SPECIALIZATION, "Shadowcraft" );
  talent.subtlety.shadowed_finishers = find_talent_spell( talent_tree::SPECIALIZATION, "Shadowed Finishers" );
  talent.subtlety.shot_in_the_dark = find_talent_spell( talent_tree::SPECIALIZATION, "Shot in the Dark" );
  talent.subtlety.shrouded_in_darkness = find_talent_spell( talent_tree::SPECIALIZATION, "Shrouded in Darkness" );
  talent.subtlety.shuriken_tornado = find_talent_spell( talent_tree::SPECIALIZATION, "Shuriken Tornado" );
  talent.subtlety.silent_storm = find_talent_spell( talent_tree::SPECIALIZATION, "Silent Storm" );
  talent.subtlety.terrifying_pace = find_talent_spell( talent_tree::SPECIALIZATION, "Terrifying Pace" );
  talent.subtlety.the_first_dance = find_talent_spell( talent_tree::SPECIALIZATION, "The First Dance" );
  talent.subtlety.the_rotten = find_talent_spell( talent_tree::SPECIALIZATION, "The Rotten" );
  talent.subtlety.umbral_edge = find_talent_spell( talent_tree::SPECIALIZATION, "Umbral Edge" );
  talent.subtlety.veiltouched = find_talent_spell( talent_tree::SPECIALIZATION, "Veiltouched" );
  talent.subtlety.warning_signs = find_talent_spell( talent_tree::SPECIALIZATION, "Warning Signs" );
  talent.subtlety.weaponmaster = find_talent_spell( talent_tree::SPECIALIZATION, "Weaponmaster", ROGUE_SUBTLETY );

  talent.subtlety.ancient_arts_1 = find_talent_spell( talent_tree::SPECIALIZATION, 1268932 );
  talent.subtlety.ancient_arts_2 = find_talent_spell( talent_tree::SPECIALIZATION, 1268936 );
  talent.subtlety.ancient_arts_3 = find_talent_spell( talent_tree::SPECIALIZATION, 1268939 );

  // Shared Talents
  spell.shadowstep = find_spell( 36554 ); // Base spell with 0 charges

  // Deathstalker Talents
  talent.deathstalker.bait_and_switch = find_talent_spell( talent_tree::HERO, "Bait and Switch" );
  talent.deathstalker.clear_the_witnesses = find_talent_spell( talent_tree::HERO, "Clear the Witnesses" );
  talent.deathstalker.corrupt_the_blood = find_talent_spell( talent_tree::HERO, "Corrupt the Blood" );
  talent.deathstalker.darkest_night = find_talent_spell( talent_tree::HERO, "Darkest Night" );
  talent.deathstalker.deathstalkers_mark = find_talent_spell( talent_tree::HERO, "Deathstalker's Mark" );
  talent.deathstalker.ethereal_cloak = find_talent_spell( talent_tree::HERO, "Ethereal Cloak" );
  talent.deathstalker.follow_the_blood = find_talent_spell( talent_tree::HERO, "Follow the Blood" );
  talent.deathstalker.hunt_them_down = find_talent_spell( talent_tree::HERO, "Hunt Them Down" );
  talent.deathstalker.lingering_darkness = find_talent_spell( talent_tree::HERO, "Lingering Darkness" );
  talent.deathstalker.mass_casualty = find_talent_spell( talent_tree::HERO, "Mass Casualty" );
  talent.deathstalker.momentum_of_despair = find_talent_spell( talent_tree::HERO, "Momentum of Despair" );
  talent.deathstalker.precise_killer = find_talent_spell( talent_tree::HERO, "Precise Killer" );
  talent.deathstalker.quietus_celeris = find_talent_spell( talent_tree::HERO, "Quietus Celeris" );
  talent.deathstalker.shadewalker = find_talent_spell( talent_tree::HERO, "Shadewalker" );
  talent.deathstalker.shroud_of_night = find_talent_spell( talent_tree::HERO, "Shroud of Night" );
  talent.deathstalker.singular_focus = find_talent_spell( talent_tree::HERO, "Singular Focus" );
  talent.deathstalker.symbolic_victory = find_talent_spell( talent_tree::HERO, "Symbolic Victory" );
  talent.deathstalker.unshakeable_drive = find_talent_spell( talent_tree::HERO, "Unshakeable Drive" );

  // Fatebound Talents
  talent.fatebound.chosens_revelry = find_talent_spell( talent_tree::HERO, "Chosen's Revelry" );
  talent.fatebound.controlled_chaos = find_talent_spell( talent_tree::HERO, "Controlled Chaos" );
  talent.fatebound.deal_fate = find_talent_spell( talent_tree::HERO, "Deal Fate" );
  talent.fatebound.deaths_arrival = find_talent_spell( talent_tree::HERO, "Death's Arrival [NYI]" );
  talent.fatebound.delivered_doom = find_talent_spell( talent_tree::HERO, "Delivered Doom" );
  talent.fatebound.destiny_defined = find_talent_spell( talent_tree::HERO, "Destiny Defined" );
  talent.fatebound.edge_case = find_talent_spell( talent_tree::HERO, "Edge Case" );
  talent.fatebound.fate_intertwined = find_talent_spell( talent_tree::HERO, "Fate Intertwined" );
  talent.fatebound.hand_of_fate = find_talent_spell( talent_tree::HERO, "Hand of Fate" );
  talent.fatebound.inexorable_march = find_talent_spell( talent_tree::HERO, "Inexorable March" );
  talent.fatebound.lucky_coin = find_talent_spell( talent_tree::HERO, "Lucky Coin" );
  talent.fatebound.mean_streak = find_talent_spell( talent_tree::HERO, "Mean Streak" );
  talent.fatebound.overflowing_purse = find_talent_spell( talent_tree::HERO, "Overflowing Purse");
  talent.fatebound.ravenholdt_mint = find_talent_spell( talent_tree::HERO, "Ravenholdt Mint" );
  talent.fatebound.rush_to_the_inevitable = find_talent_spell( talent_tree::HERO, "Rush to the Inevitable" );
  talent.fatebound.sometimes_lucky = find_talent_spell( talent_tree::HERO, "Sometimes Lucky" );
  talent.fatebound.tempted_fate = find_talent_spell( talent_tree::HERO, "Tempted Fate" );

  // Trickster Talents
  talent.trickster.clever_combatant = find_talent_spell( talent_tree::HERO, "Clever Combatant" );
  talent.trickster.cloud_cover = find_talent_spell( talent_tree::HERO, "Cloud Cover" );
  talent.trickster.coup_de_grace = find_talent_spell( talent_tree::HERO, "Coup de Grace" );
  talent.trickster.devious_distractions = find_talent_spell( talent_tree::HERO, "Devious Distractions" );
  talent.trickster.disorienting_strikes = find_talent_spell( talent_tree::HERO, "Disorienting Strikes" );
  talent.trickster.dont_be_suspicious = find_talent_spell( talent_tree::HERO, "Don't Be Suspicious" );
  talent.trickster.flashing_steel = find_talent_spell( talent_tree::HERO, "Flashing Steel" );
  talent.trickster.flawless_form = find_talent_spell( talent_tree::HERO, "Flawless Form" );
  talent.trickster.flickerstrike = find_talent_spell( talent_tree::HERO, "Flickerstrike" );
  talent.trickster.hoodwink = find_talent_spell( talent_tree::HERO, "Hoodwink" );
  talent.trickster.mirrors = find_talent_spell( talent_tree::HERO, "Mirrors" );
  talent.trickster.nimble_flurry = find_talent_spell( talent_tree::HERO, "Nimble Flurry" );
  talent.trickster.no_scruples = find_talent_spell( talent_tree::HERO, "No Scruples" );
  talent.trickster.smoke = find_talent_spell( talent_tree::HERO, "Smoke" );
  talent.trickster.so_tricky = find_talent_spell( talent_tree::HERO, "So Tricky" );
  talent.trickster.surprising_strikes = find_talent_spell( talent_tree::HERO, "Surprising Strikes" );
  talent.trickster.thousand_cuts = find_talent_spell( talent_tree::HERO, "Thousand Cuts" );
  talent.trickster.unseen_blade = find_talent_spell( talent_tree::HERO, "Unseen Blade" );

  // Class Background Spells
  spell.cold_blood_buff = talent.rogue.cold_blooded_killer->effectN( 1 ).trigger();
  spell.echoing_reprimand_buff = talent.rogue.echoing_reprimand->ok() ? find_spell( 470671 ) : spell_data_t::not_found();
  spell.echoing_reprimand_damage = talent.rogue.echoing_reprimand->ok() ? find_spell( 470672 ) : spell_data_t::not_found();
  spell.leeching_poison_buff = talent.rogue.leeching_poison->ok() ? find_spell( 108211 ) : spell_data_t::not_found();
  // BracketSim: the conduit Recuperator (231) builds the heal without the talent (slice_and_dice_t), so it needs the
  // spell too - without it a level 60 rogue with the conduit and no talent failed to start (22 Oct 2026).
  spell.recuperator_heal = talent.rogue.recuperator->ok() || legacy_conduits.has( 231 ) ? find_spell( 426605 ) : spell_data_t::not_found();
  spell.shadowstep_buff = spec.shadowstep->ok() ? find_spell( 36554 ) : spell_data_t::not_found();
  spell.subterfuge_buff = talent.rogue.subterfuge->ok() ? find_spell( 115192 ) : spell_data_t::not_found();
  spell.thistle_tea = talent.rogue.thistle_tea_auto->ok() ? talent.rogue.thistle_tea_auto->effectN( 1 ).trigger() :
    ( talent.rogue.thistle_tea_ability->ok() ? talent.rogue.thistle_tea_ability : spell_data_t::not_found() );
  spell.vanish_buff = spell.vanish->ok() ? find_spell( 11327 ) : spell_data_t::not_found();

  // Hero Talent Background Spells
  // Deathstalker
  spell.darkest_night_buff = talent.deathstalker.darkest_night->ok() ? find_spell( 457280 ) : spell_data_t::not_found();
  spell.unshakeable_drive_buff = talent.deathstalker.deathstalkers_mark->ok() ? find_spell( 1248775 ) : spell_data_t::not_found();
  spell.deathstalkers_mark_damage = talent.deathstalker.deathstalkers_mark->ok() ? find_spell( 457157 ) : spell_data_t::not_found();
  spell.deathstalkers_mark_debuff = talent.deathstalker.deathstalkers_mark->ok() ? find_spell( 457129 ) : spell_data_t::not_found();
  spell.hunt_them_down_damage = talent.deathstalker.hunt_them_down->ok() ? find_spell( 457193 ) : spell_data_t::not_found();
  spell.lingering_darkness_buff = talent.deathstalker.lingering_darkness->ok() ? find_spell( 457273 ) : spell_data_t::not_found();
  spell.mass_casualty_damage = talent.deathstalker.mass_casualty->ok() ? find_spell( 1273061 ) : spell_data_t::not_found();
  spell.momentum_of_despair_buff = talent.deathstalker.momentum_of_despair->effectN( 1 ).trigger();
  spell.singular_focus_damage = talent.deathstalker.singular_focus->ok() ? find_spell( 457236 ) : spell_data_t::not_found();
  spell.symbolic_victory_buff = talent.deathstalker.symbolic_victory->ok() ? find_spell( 457167 ) : spell_data_t::not_found();
  
  // Fatebound
  spell.fatebound_coin_flips = talent.fatebound.hand_of_fate->ok() ? find_spell( 1249093 ) : spell_data_t::not_found();
  spell.fatebound_coin_heads_buff = talent.fatebound.hand_of_fate->ok() ? find_spell( 452923 ) : spell_data_t::not_found();
  spell.fatebound_coin_tails_buff = talent.fatebound.hand_of_fate->ok() ? find_spell( 452917 ) : spell_data_t::not_found();
  spell.fatebound_coin_tails = talent.fatebound.hand_of_fate->ok() ? find_spell( 452538 ) : spell_data_t::not_found();
  spell.fatebound_lucky_coin_buff = talent.fatebound.lucky_coin->ok() ? find_spell( 1248971 ) : spell_data_t::not_found();
  spell.deal_fate_energize = talent.fatebound.deal_fate->ok() ? find_spell( 454421 ) : spell_data_t::not_found();

  // Trickster
  spell.cloud_cover_buff = talent.trickster.cloud_cover->ok() ? find_spell( 441587 ) : spell_data_t::not_found();
  spell.cloud_cover_aura = talent.trickster.cloud_cover->ok() ? find_spell( 441640 ) : spell_data_t::not_found();
  spell.coup_de_grace = talent.trickster.coup_de_grace->ok() ? find_spell( 441776 ) : spell_data_t::not_found();
  spell.coup_de_grace_damage_1 = talent.trickster.coup_de_grace->ok() ? ( specialization() == ROGUE_SUBTLETY ? find_spell( 462241 ) : find_spell( 462140 ) ) : spell_data_t::not_found();
  spell.coup_de_grace_damage_2 = talent.trickster.coup_de_grace->ok() ? ( specialization() == ROGUE_SUBTLETY ? find_spell( 462242 ) : find_spell( 462239 ) ) : spell_data_t::not_found();
  spell.coup_de_grace_damage_3 = talent.trickster.coup_de_grace->ok() ? ( specialization() == ROGUE_SUBTLETY ? find_spell( 462243 ) : find_spell( 462240 ) ) : spell_data_t::not_found();
  spell.coup_de_grace_damage_bonus_1 = talent.trickster.coup_de_grace->ok() && talent.subtlety.shadowed_finishers->ok() ? find_spell( 462244 ) : spell_data_t::not_found();
  spell.coup_de_grace_damage_bonus_2 = talent.trickster.coup_de_grace->ok() && talent.subtlety.shadowed_finishers->ok() ? find_spell( 462247 ) : spell_data_t::not_found();
  spell.coup_de_grace_damage_bonus_3 = talent.trickster.coup_de_grace->ok() && talent.subtlety.shadowed_finishers->ok() ? find_spell( 462248 ) : spell_data_t::not_found();
  spell.escalating_blade_buff = talent.trickster.coup_de_grace->ok() ? find_spell( 441786 ) : spell_data_t::not_found();
  spell.unseen_blade = talent.trickster.unseen_blade->ok() ? find_spell( 441144 ) : spell_data_t::not_found();
  spell.unseen_blade_buff = talent.trickster.unseen_blade->ok() ? find_spell( 459485 ) : spell_data_t::not_found();
  spell.fazed_debuff = talent.trickster.unseen_blade->ok() ? find_spell( 441224 ) : spell_data_t::not_found();
  spell.flawless_form_buff = ( talent.trickster.flawless_form->ok() || talent.trickster.coup_de_grace->ok() ) ? find_spell( 441326 ) : spell_data_t::not_found();
  spell.nimble_flurry_damage = talent.trickster.nimble_flurry->ok() ? find_spell( 459497 ) : spell_data_t::not_found();

  // Spec Background Spells
  // Assassination
  spec.amplifying_poison_debuff = talent.assassination.amplifying_poison->effectN( 3 ).trigger();
  spec.blindside_buff = talent.assassination.blindside->ok() ? find_spell( 121153 ) : spell_data_t::not_found();
  spec.caustic_spatter_buff = talent.assassination.caustic_spatter->ok() ? find_spell( 421976 ) : spell_data_t::not_found();
  spec.caustic_spatter_damage = talent.assassination.caustic_spatter->ok() ? find_spell( 421979 ) : spell_data_t::not_found();
  spec.dashing_scoundrel_gain = talent.assassination.dashing_scoundrel->ok() ? talent.assassination.dashing_scoundrel->effectN( 2 ).resource( RESOURCE_ENERGY ) : 0.0;
  spec.deadly_poison_instant = talent.assassination.deadly_poison->ok() ? find_spell( 113780 ) : spell_data_t::not_found();
  // BracketSim legacy compatibility: the Doomblade RUNEFORGE (7116) drives the
  // same bleed as the modern talent of the same name, so the spell lookup is
  // widened rather than a second one added. Without this the runeforge's copy
  // has no spell data and the actor does nothing - the documented trap that
  // already caught Superstrain, Burning Wound and Collective Anguish.
  spec.doomblade_debuff = ( talent.assassination.doomblade->ok() || legendary.doomblade )
                              ? find_spell( 394021 )
                              : spell_data_t::not_found();
  spec.finish_the_job_buff = talent.assassination.finish_the_job->ok() ? find_spell( 1249810 ) : spell_data_t::not_found();
  spec.improved_garrote_buff = talent.assassination.improved_garrote->ok() ? find_spell( 392401 ) : spell_data_t::not_found();
  spec.implacable_damage = talent.assassination.implacable_3->ok() ? find_spell( 1265787 ) : spell_data_t::not_found();
  spec.implacable_damage_nature = talent.assassination.implacable_3->ok() ? find_spell( 1265794 ) : spell_data_t::not_found();
  spec.implacable_damage_physical = talent.assassination.implacable_3->ok() ? find_spell( 1265795 ) : spell_data_t::not_found();
  spec.implacable_energize = talent.assassination.implacable_1->ok() ? find_spell( 1298870 ) : spell_data_t::not_found();
  spec.internal_bleeding_debuff = talent.assassination.internal_bleeding->ok() ? find_spell( 381628 ) : spell_data_t::not_found();
  spec.kingsbane_buff = talent.assassination.kingsbane->ok() ? find_spell( 394095 ) : spell_data_t::not_found();
  spec.poison_bomb_driver = talent.assassination.poison_bomb->ok() ? find_spell( 255545 ) : spell_data_t::not_found();
  spec.poison_bomb_damage = talent.assassination.poison_bomb->ok() ? find_spell( 255546 ) : spell_data_t::not_found();
  spec.poisoners_drive_energize = talent.assassination.poisoners_drive->ok() ? find_spell( 1250319 ) : spell_data_t::not_found();
  spec.regicides_reward_buff = talent.assassination.regicides_reward->ok() ? find_spell( 1250331 ) : spell_data_t::not_found();
  spec.scent_of_blood_buff = talent.assassination.scent_of_blood->ok() ? find_spell( 394080 ) : spell_data_t::not_found();
  spec.secondary_poisoning_damage = talent.assassination.secondary_poisoning->ok() ? find_spell( 1250216 ) : spell_data_t::not_found();
  spec.zoldyck_insignia = talent.assassination.zoldyck_recipe->ok() ? talent.assassination.zoldyck_recipe : spell_data_t::not_found();

  // Outlaw
  spec.ace_up_your_sleeve_energize = talent.outlaw.ace_up_your_sleeve->ok() ? find_spell( 394120 ) : spell_data_t::not_found();
  spec.acrobatic_strikes_buff = talent.outlaw.acrobatic_strikes->ok() ? find_spell( 455144 ) : spell_data_t::not_found();
  spec.audacity_buff = talent.outlaw.audacity->ok() ? find_spell( 386270 ) : spell_data_t::not_found();
  spec.blade_flurry_attack = spec.blade_flurry->ok() ? find_spell( 22482 ) : spell_data_t::not_found();
  spec.blade_flurry_instant_attack = spec.blade_flurry->ok() ? 
    ( talent.outlaw.deft_maneuvers->ok() ? find_spell( 429951 ) : find_spell( 331850 ) ) : spell_data_t::not_found();
  spec.blade_rush_attack = talent.outlaw.blade_rush->ok() ? find_spell( 271881 ) : spell_data_t::not_found();
  spec.blade_rush_energize = talent.outlaw.blade_rush->ok() ? find_spell( 271896 ) : spell_data_t::not_found();
  spec.deadly_pursuit_buff = talent.outlaw.deadly_pursuit->ok() ? find_spell( 1259613 ) : spell_data_t::not_found();
  spec.deadly_pursuit_cdr_buff = talent.outlaw.deadly_pursuit->ok() ? find_spell( 1259614 ) : spell_data_t::not_found();
  spec.flickering_steel_energize = talent.outlaw.flickering_steel->ok() ? find_spell( 1259493 ) : spell_data_t::not_found();
  spec.gravedigger_buff = talent.outlaw.gravedigger_3->ok() ? find_spell( 1265935 ) : spell_data_t::not_found();
  spec.gravedigger_energize = talent.outlaw.gravedigger_3->ok() ? find_spell( 1279356 ) : spell_data_t::not_found();
  spec.improved_adrenaline_rush_energize = talent.outlaw.improved_adrenaline_rush->ok() ? find_spell( 395424 ) : spell_data_t::not_found();
  spec.killing_spree_mh_attack = talent.outlaw.killing_spree->ok() ? find_spell( 57841 ) : spell_data_t::not_found();
  spec.killing_spree_oh_attack = talent.outlaw.killing_spree->ok() ? find_spell( 57842 ) : spell_data_t::not_found();
  spec.killing_spree_energize = talent.outlaw.killing_spree->ok() ? find_spell( 1235074 ) : spell_data_t::not_found();
  spec.opportunity_buff = talent.outlaw.opportunity->ok() ? find_spell( 195627 ) : spell_data_t::not_found();
  spec.palmed_bullets_buff = talent.outlaw.gravedigger_3->ok() ? find_spell( 1265931 ) : spell_data_t::not_found();
  spec.quick_draw_energize = talent.outlaw.quick_draw->ok() ? find_spell( 1254567 ) : spell_data_t::not_found();
  spec.scoundrel_strike_attack = talent.outlaw.gravedigger_2->ok() ? find_spell( 1265918 ) : spell_data_t::not_found();
  spec.sinister_strike_extra_attack = talent.outlaw.opportunity->ok() ? find_spell( 197834 ) : spell_data_t::not_found();
  spec.zero_in_buff = talent.outlaw.zero_in->ok() ? find_spell( 1259486 ) : spell_data_t::not_found();

  spec.one_of_a_kind = spec.roll_the_bones->ok() ? find_spell( 1214933 ) : spell_data_t::not_found();
  spec.double_trouble = spec.roll_the_bones->ok() ? find_spell( 1214934 ) : spell_data_t::not_found();
  spec.triple_threat = spec.roll_the_bones->ok() ? find_spell( 1214935 ) : spell_data_t::not_found();
  spec.jackpot = spec.roll_the_bones->ok() ? find_spell( 1214937 ) : spell_data_t::not_found();

  // Subtlety
  spec.ancient_arts_buff = talent.subtlety.ancient_arts_3->ok() ? find_spell( 1269163 ) : spell_data_t::not_found();
  spec.black_powder_shadow_attack = talent.subtlety.shadowed_finishers->ok() ? find_spell( 319190 ) : spell_data_t::not_found();
  spec.deepening_shadows_buff = talent.subtlety.deepening_shadows->ok() ? find_spell( 1271702 ) : spell_data_t::not_found();
  spec.eviscerate_shadow_attack = talent.subtlety.shadowed_finishers->ok() ? find_spell( 328082 ) : spell_data_t::not_found();
  spec.find_weakness_buff = talent.subtlety.find_weakness->ok() ? find_spell( 1264521 ) : spell_data_t::not_found();
  spec.goremaws_bite_finisher_damage = talent.subtlety.goremaws_bite->ok() ? find_spell( 1309309 ) : spell_data_t::not_found();
  spec.goremaws_bite_finisher_debuff = talent.subtlety.goremaws_bite->ok() ? find_spell( 1309274 ) : spell_data_t::not_found();
  spec.lashe_macabre_attack = talent.subtlety.danse_macabre->ok() ? find_spell( 1264397 ) : spell_data_t::not_found();
  spec.lingering_shadow_attack = talent.subtlety.lingering_shadow->ok() ? find_spell( 386081 ) : spell_data_t::not_found();
  spec.lingering_shadow_buff = talent.subtlety.lingering_shadow->ok() ? find_spell( 385960 ) : spell_data_t::not_found();
  spec.master_of_shadows_buff = talent.subtlety.master_of_shadows->ok() ? find_spell( 196980 ) : spell_data_t::not_found();
  spec.premeditation_buff = talent.subtlety.premeditation->ok() ? find_spell( 343173 ) : spell_data_t::not_found();
  spec.relentless_strikes_energize = talent.subtlety.relentless_strikes->ok() ? find_spell( 98440 ) : spell_data_t::not_found();
  spec.secret_technique_attack = spec.secret_technique->ok() ? find_spell( 280720 ) : spell_data_t::not_found();
  spec.secret_technique_clone_attack = spec.secret_technique->ok() ? find_spell( 282449 ) : spell_data_t::not_found();
  spec.secret_technique_clone_trigger_1 = spec.secret_technique->ok() ? find_spell( 282438 ) : spell_data_t::not_found();
  spec.secret_technique_clone_trigger_2 = spec.secret_technique->ok() ? find_spell( 282439 ) : spell_data_t::not_found();
  spec.secret_technique_clone_trigger_ancient_arts = spec.secret_technique->ok() && talent.subtlety.ancient_arts_3->ok() ? find_spell( 1269579 ) : spell_data_t::not_found();
  spec.shadowstrike_stealth_buff = spec.shadowstrike->ok() ? find_spell( 245623 ) : spell_data_t::not_found();
  spec.shadow_blades_attack = ( talent.subtlety.shadow_blades->ok() || legendary.toxic_onslaught ) ? find_spell( 279043 ) : spell_data_t::not_found();
  spec.shadow_focus_buff = talent.subtlety.shadow_focus->ok() ? find_spell( 112942 ) : spell_data_t::not_found();
  spec.shadow_techniques_energize = spec.shadow_techniques->ok() ? find_spell( 196911 ) : spell_data_t::not_found();
  spec.shot_in_the_dark_buff = talent.subtlety.shot_in_the_dark->ok() ? find_spell( 257506 ) : spell_data_t::not_found();
  spec.silent_storm_buff = talent.subtlety.silent_storm->ok() ? find_spell( 385727 ) : spell_data_t::not_found();
  spec.the_first_dance_buff = talent.subtlety.the_first_dance->ok() ? find_spell( 470678 ) : spell_data_t::not_found();

  spec.shadow_clone_backstab_attack = find_spell( 1269209, ROGUE_SUBTLETY );
  spec.shadow_clone_black_powder_attack = find_spell( 1269565, ROGUE_SUBTLETY );
  spec.shadow_clone_eviscerate_attack = find_spell( 1269205, ROGUE_SUBTLETY );
  spec.shadow_clone_gloomblade_attack = find_spell( 1269214, ROGUE_SUBTLETY );
  spec.shadow_clone_goremaws_bite_attack = find_spell( 1269217, ROGUE_SUBTLETY );
  spec.shadow_clone_secret_technique_attack = find_spell( 1269560, ROGUE_SUBTLETY );
  spec.shadow_clone_shadowstrike_attack = find_spell( 1269336, ROGUE_SUBTLETY );
  spec.shadow_clone_shuriken_storm_attack = find_spell( 1269340, ROGUE_SUBTLETY );
  spec.shadow_clone_shuriken_toss_attack = find_spell( 1269343, ROGUE_SUBTLETY );

  // Set Bonus Items ========================================================

  set_bonuses.mid1_assassination_2pc = sets->set( ROGUE_ASSASSINATION, MID1, B2 );
  set_bonuses.mid1_assassination_4pc = sets->set( ROGUE_ASSASSINATION, MID1, B4 );
  set_bonuses.mid1_outlaw_2pc = sets->set( ROGUE_OUTLAW, MID1, B2 );
  set_bonuses.mid1_outlaw_4pc = sets->set( ROGUE_OUTLAW, MID1, B4 );
  set_bonuses.mid1_subtlety_2pc = sets->set( ROGUE_SUBTLETY, MID1, B2 );
  set_bonuses.mid1_subtlety_4pc = sets->set( ROGUE_SUBTLETY, MID1, B4 );
  
  set_bonuses.mid2_assassination_2pc = sets->set( ROGUE_ASSASSINATION, MID2, B2 );
  set_bonuses.mid2_assassination_4pc = sets->set( ROGUE_ASSASSINATION, MID2, B4 );
  set_bonuses.mid2_outlaw_2pc = sets->set( ROGUE_OUTLAW, MID2, B2 );
  set_bonuses.mid2_outlaw_4pc = sets->set( ROGUE_OUTLAW, MID2, B4 );
  set_bonuses.mid2_subtlety_2pc = sets->set( ROGUE_SUBTLETY, MID2, B2 );
  set_bonuses.mid2_subtlety_4pc = sets->set( ROGUE_SUBTLETY, MID2, B4 );

  set_bonuses.mid3_assassination_2pc = sets->set( ROGUE_ASSASSINATION, MID3, B2 );
  set_bonuses.mid3_assassination_4pc = sets->set( ROGUE_ASSASSINATION, MID3, B4 );
  set_bonuses.mid3_outlaw_2pc = sets->set( ROGUE_OUTLAW, MID3, B2 );
  set_bonuses.mid3_outlaw_4pc = sets->set( ROGUE_OUTLAW, MID3, B4 );
  set_bonuses.mid3_subtlety_2pc = sets->set( ROGUE_SUBTLETY, MID3, B2 );
  set_bonuses.mid3_subtlety_4pc = sets->set( ROGUE_SUBTLETY, MID3, B4 );

  spec.mid2_outlaw_4pc_buff = set_bonuses.mid2_outlaw_4pc->effectN( 1 ).trigger();

  spec.mid3_assassination_2pc_attack = set_bonuses.mid3_assassination_2pc->effectN( 2 ).trigger();
  spec.mid3_assassination_2pc_energize = set_bonuses.mid3_assassination_2pc->ok() ? find_spell( 1325376 ) : spell_data_t::not_found();
  spec.mid3_outlaw_2pc_attack = set_bonuses.mid3_outlaw_2pc->ok() ? find_spell( 1325651 ) : spell_data_t::not_found();
  spec.mid3_outlaw_2pc_energize = spec.mid3_outlaw_2pc_attack->effectN( 2 ).trigger();
  spec.mid3_outlaw_4pc_buff = set_bonuses.mid3_outlaw_4pc->ok() ? find_spell( 1325737 ) : spell_data_t::not_found();
  spec.mid3_subtlety_2pc_buff = set_bonuses.mid3_subtlety_2pc->ok() ? find_spell( 1330620 ) : spell_data_t::not_found();
  spec.mid3_subtlety_4pc_attack = set_bonuses.mid3_subtlety_4pc->ok() ? find_spell( 1331102 ) : spell_data_t::not_found();
  spec.mid3_subtlety_4pc_clone_trigger = set_bonuses.mid3_subtlety_4pc->ok() ? find_spell( 1331026 ) : spell_data_t::not_found();

  // Register passives ======================================================

  // Vigor value is divided by 10 due to ancient scripted support for the per-CP spend mechanics
  if ( talent.rogue.alacrity->ok() )
  {
    register_passive_effect_override( talent.rogue.alacrity->effectN( 1 ),
                                      talent.rogue.alacrity->effectN( 1 ).base_value() / 10 );
  }

  // Extra CPs from Improved Ambush is reported separatedly and manually handled within the action
  register_passive_effect_mask( talent.rogue.improved_ambush, effect_mask_t( true ).disable( 1 ) );
  
  // Dragon-Tempered Blades percentage effect needs to modify the dynamic flat buffs, not just be passive
  register_passive_effect_mask( talent.assassination.dragon_tempered_blades, effect_mask_t( true ).disable( 2 ) );

  // Summarily Dispatched effect 2 needs special handling due to the dynamic modifier from Between the Eyes
  register_passive_effect_mask( talent.outlaw.summarily_dispatched, effect_mask_t( true ).disable( 2 ) );

  // Improved Secret Technique doesn't double dip on the pet modifier
  register_passive_affect_list( talent.subtlety.improved_secret_technique, affect_list_t( 1 ).remove_spell( 282449 ) );

  // Corrupt the blood effects are exclusive per spec
  register_passive_effect_mask( talent.deathstalker.corrupt_the_blood, specialization() == ROGUE_ASSASSINATION ?
                                effect_mask_t( false ).enable( 1 ) :
                                effect_mask_t( false ).enable( 2 ) );

  // Fatebound Tails modifier from Hand of Fate appears to be unused for Outlaw
  register_passive_effect_mask( talent.fatebound.hand_of_fate, specialization() == ROGUE_OUTLAW ?
                                effect_mask_t( true ).disable( 5 ) :
                                effect_mask_t( true ) );

  parse_all_class_passives();
  parse_all_passive_talents();
  parse_all_passive_sets();
  parse_raid_buffs();

  // Active Spells ==========================================================

  auto_attack = new actions::auto_melee_attack_t( this, "" );

  if ( legendary.essence_of_bloodfang )
    active.bloodfang = get_background_action<actions::bloodfang_t>( "bloodfang" );

  // BracketSim legacy compatibility: Flagellation's per-combo-point lash.
  if ( legacy_covenant.flagellation->ok() )
    active.legacy_flagellation_lash =
        get_background_action<actions::legacy_flagellation_lash_t>( "flagellation_lash" );

  if ( talent.rogue.echoing_reprimand->ok() )
  {
    active.echoing_reprimand = get_background_action<actions::echoing_reprimand_t>( "echoing_reprimand" );
  }

  if ( talent.rogue.thistle_tea_auto->ok() )
  {
    active.thistle_tea_auto = get_background_action<actions::thistle_tea_t>( "thistle_tea_auto" );
  }

  // Legacy Azerite
  if ( azerite.double_dose.ok() )
  {
    active.legacy_double_dose = get_background_action<actions::legacy_double_dose_t>( "legacy_double_dose" );
  }

  if ( legendary.akaaris_soul_fragment )
    active.legacy_akaaris_shadowstrike =
      get_background_action<actions::legacy_akaaris_shadowstrike_t>( "legacy_akaaris_soul_fragment" );

  if ( azerite.nothing_personal.ok() )
  {
    active.legacy_nothing_personal =
      get_background_action<actions::legacy_nothing_personal_t>( "legacy_nothing_personal" );
  }

  // Any spec that spends Combo Points on a target with Rupture (30 Sep 2026: picked as Subtlety, it keeps working as
  // Assassination - the trait names Rupture, which both specs cast).
  if ( azerite.replicating_shadows.ok() )
  {
    active.legacy_replicating_shadows =
      get_background_action<actions::legacy_replicating_shadows_t>( "legacy_replicating_shadows" );
    // The Rupture copy it spreads, registered so the action can look it up.
    get_secondary_trigger_action<actions::rupture_t>(
      secondary_trigger::LEGACY_REPLICATING_SHADOWS, "legacy_replicating_shadows_rupture", spec.rupture );
  }

  // Assassination
  if ( talent.assassination.internal_bleeding->ok() )
  {
    active.internal_bleeding = get_secondary_trigger_action<actions::internal_bleeding_t>(
      secondary_trigger::INTERNAL_BLEEDING, "internal_bleeding" );
  }

  if ( talent.assassination.caustic_spatter->ok() )
  {
    active.caustic_spatter = get_background_action<actions::caustic_spatter_t>( "caustic_spatter" );
  }

  if ( talent.assassination.doomblade->ok() || legendary.doomblade )
  {
    active.doomblade = get_background_action<actions::doomblade_t>( "mutilated_flesh" );
  }

  if ( talent.assassination.poison_bomb->ok() )
  {
    active.poison_bomb = get_background_action<actions::poison_bomb_t>( "poison_bomb" );
  }

  if ( talent.assassination.secondary_poisoning->ok() )
  {
    active.secondary_poisoning = get_background_action<actions::secondary_poisoning_t>( "secondary_poisoning" );
  }

  // Outlaw
  if ( mastery.main_gauche->ok() )
  {
    active.main_gauche = get_secondary_trigger_action<actions::main_gauche_t>(
      secondary_trigger::MAIN_GAUCHE, "main_gauche" );
  }

  if ( spec.blade_flurry_attack->ok() )
  {
    active.blade_flurry = get_background_action<actions::blade_flurry_attack_t>( "blade_flurry_attack" );
  }

  if ( talent.outlaw.fan_the_hammer->ok() )
  {
    active.fan_the_hammer = get_secondary_trigger_action<actions::pistol_shot_t>(
      secondary_trigger::FAN_THE_HAMMER, "pistol_shot_fan_the_hammer" );
    active.fan_the_hammer->not_a_proc = true; // Scripted foreground cast, can trigger cast procs
    active.fan_the_hammer->energize_type = action_energize::NONE; // Fan the Hammer itself does not generate CPs, only from Quick Draw
  }

  if ( legendary.concealed_blunderbuss )
  {
    active.concealed_blunderbuss = get_secondary_trigger_action<actions::pistol_shot_t>(
      secondary_trigger::CONCEALED_BLUNDERBUSS, "pistol_shot_concealed_blunderbuss" );
  }

  if ( talent.outlaw.gravedigger_2->ok() )
  {
    active.scoundrel_strike.dispatch = get_secondary_trigger_action<actions::scoundrel_strike_t>(
      secondary_trigger::SCOUNDREL_STRIKE, "scoundrel_strike_dispatch" );
    active.scoundrel_strike.coup_de_grace = get_secondary_trigger_action<actions::scoundrel_strike_t>(
      secondary_trigger::SCOUNDREL_STRIKE, "scoundrel_strike_coup_de_grace" );
  }

  // BracketSim legacy compatibility: Toxic Onslaught gives Assassination and Outlaw Shadow Blades too.
  if ( legendary.toxic_onslaught && specialization() != ROGUE_SUBTLETY )
    active.shadow_blades_attack = get_background_action<actions::shadow_blades_attack_t>( "shadow_blades_attack" );

  if ( set_bonuses.mid3_outlaw_2pc->ok() )
  {
    active.void_bullet = get_secondary_trigger_action<actions::pistol_shot_t::void_bullet_t>(
      secondary_trigger::VOID_BULLET, "pistol_shot_void_bullet" );
  }

  // Subtlety
  if ( specialization() == ROGUE_SUBTLETY )
  {
    active.shadow_blades_attack = get_background_action<actions::shadow_blades_attack_t>( "shadow_blades_attack" );

    active.shadow_clone_attack.backstab = get_secondary_trigger_action<actions::shadow_clone_t>(
      secondary_trigger::SHADOW_CLONE, "backstab_shadow_clone", spec.shadow_clone_backstab_attack );
    active.shadow_clone_attack.black_powder = get_secondary_trigger_action<actions::black_powder_t::black_powder_shadow_clone_t>(
      secondary_trigger::SHADOW_CLONE, "black_powder_shadow_clone", spec.shadow_clone_black_powder_attack );
    active.shadow_clone_attack.coup_de_grace = get_secondary_trigger_action<actions::coup_de_grace_t::coup_de_grace_shadow_clone_t>(
      secondary_trigger::SHADOW_CLONE, "coup_de_grace_shadow_clone", spec.shadow_clone_eviscerate_attack );
    active.shadow_clone_attack.eviscerate = get_secondary_trigger_action<actions::shadow_clone_t>(
      secondary_trigger::SHADOW_CLONE, "eviscerate_shadow_clone", spec.shadow_clone_eviscerate_attack );
    active.shadow_clone_attack.gloomblade = get_secondary_trigger_action<actions::shadow_clone_t>(
      secondary_trigger::SHADOW_CLONE, "gloomblade_shadow_clone", spec.shadow_clone_gloomblade_attack );
    active.shadow_clone_attack.goremaws_bite = get_secondary_trigger_action<actions::shadow_clone_t>(
      secondary_trigger::SHADOW_CLONE, "goremaws_bite_shadow_clone", spec.shadow_clone_goremaws_bite_attack );
    active.shadow_clone_attack.secret_technique = get_secondary_trigger_action<actions::secret_technique_t::secret_technique_shadow_clone_t>(
      secondary_trigger::SHADOW_CLONE, "secret_technique_shadow_clone", spec.shadow_clone_secret_technique_attack );
    active.shadow_clone_attack.shadowstrike = get_secondary_trigger_action<actions::shadow_clone_t>(
      secondary_trigger::SHADOW_CLONE, "shadowstrike_shadow_clone", spec.shadow_clone_shadowstrike_attack );
    active.shadow_clone_attack.shuriken_storm = get_secondary_trigger_action<actions::shuriken_storm_t::shuriken_storm_shadow_clone_t>(
      secondary_trigger::SHADOW_CLONE, "shuriken_storm_shadow_clone", spec.shadow_clone_shuriken_storm_attack );
    active.shadow_clone_attack.shuriken_toss = get_secondary_trigger_action<actions::shadow_clone_t>(
      secondary_trigger::SHADOW_CLONE, "shuriken_toss_shadow_clone", spec.shadow_clone_shuriken_toss_attack );

    if ( talent.subtlety.shuriken_tornado->ok() )
    {
      active.shadow_clone_attack.shuriken_tornado = get_secondary_trigger_action<actions::shuriken_storm_t::shuriken_storm_shadow_clone_t>(
        secondary_trigger::SHADOW_CLONE, "shuriken_storm_tornado_clone", spec.shadow_clone_shuriken_storm_attack, false );
    }

    if ( talent.subtlety.weaponmaster->ok() )
    {
      active.shadow_clone_attack.weaponmaster.backstab = get_secondary_trigger_action<actions::shadow_clone_t>(
        secondary_trigger::SHADOW_CLONE, "backstab_weaponmaster_clone", spec.shadow_clone_backstab_attack, false );
      active.shadow_clone_attack.weaponmaster.gloomblade = get_secondary_trigger_action<actions::shadow_clone_t>(
        secondary_trigger::SHADOW_CLONE, "gloomblade_weaponmaster_clone", spec.shadow_clone_gloomblade_attack, false );
      active.shadow_clone_attack.weaponmaster.shadowstrike = get_secondary_trigger_action<actions::shadow_clone_t>(
        secondary_trigger::SHADOW_CLONE, "shadowstrike_weaponmaster_clone", spec.shadow_clone_shadowstrike_attack, false );
    }

    if ( talent.subtlety.lingering_shadow->ok() )
    {
      active.shadow_clone_attack.backstab->affected_by.lingering_shadow.direct = true;
      active.shadow_clone_attack.gloomblade->affected_by.lingering_shadow.direct = true;

      if ( talent.subtlety.weaponmaster->ok() )
      {
        active.shadow_clone_attack.weaponmaster.backstab->affected_by.lingering_shadow.direct = true;
        active.shadow_clone_attack.weaponmaster.gloomblade->affected_by.lingering_shadow.direct = true;
      }

      active.shadow_clone_attack.eviscerate->affected_by.lingering_shadow.direct = set_bonuses.mid2_subtlety_4pc->ok();
      active.shadow_clone_attack.eviscerate->affected_by.lingering_shadow.direct_percent = set_bonuses.mid2_subtlety_4pc->effectN( 1 ).percent();
    }

    active.shadow_clone_attack.eviscerate->affected_by.darkest_night = true;
    active.shadow_clone_attack.eviscerate->affected_by.darkest_night_crit = true;

    cooldowns.shadow_techniques_icd->duration = spec.shadow_techniques_energize->internal_cooldown();
  }

  if ( talent.subtlety.danse_macabre->ok() )
  {
    active.lashe_macabre = get_background_action<actions::lashe_macabre_t>( "lashe_macabre" );
    cooldowns.dance_macabre_icd->duration = talent.subtlety.danse_macabre->internal_cooldown();
  }

  if ( talent.subtlety.goremaws_bite->ok() )
  {
    active.goremaws_bite = get_background_action<actions::goremaws_bite_t::goremaws_bite_finisher_damage_t>( "goremaws_bite_finisher" );
  }

  if ( talent.subtlety.lingering_shadow->ok() )
  {
    active.lingering_shadow = get_background_action<actions::lingering_shadow_t>( "lingering_shadow" );
  }

  if ( talent.subtlety.weaponmaster->ok() )
  {
    cooldowns.weaponmaster->base_duration = talent.subtlety.weaponmaster->internal_cooldown();
  }

  // Deathstalker
  if ( talent.deathstalker.deathstalkers_mark->ok() )
  {
    active.deathstalker.deathstalkers_mark = get_background_action<actions::deathstalkers_mark_t>( "deathstalkers_mark" );
  }

  if ( talent.deathstalker.hunt_them_down->ok() )
  {
    active.deathstalker.hunt_them_down = get_background_action<actions::hunt_them_down_t>( "hunt_them_down" );
  }

  if ( talent.deathstalker.mass_casualty->ok() )
  {
    active.deathstalker.mass_casualty = get_background_action<actions::mass_casualty_t>( "mass_casualty" );
  }

  if ( talent.deathstalker.singular_focus->ok() )
  {
    active.deathstalker.singular_focus = get_background_action<actions::singular_focus_t>( "singular_focus" );
  }

  // Fatebound
  if ( talent.fatebound.hand_of_fate->ok() )
  {
    active.fatebound.fatebound_coin_tails =
      get_secondary_trigger_action<actions::fatebound_coin_tails_t>( secondary_trigger::HAND_OF_FATE, "fatebound_coin_tails" );
    active.fatebound.fatebound_coin_tails->not_a_proc = true; // Scripted foreground cast, can trigger cast procs

    // Stats wrapper to group these for reporting purposes
    get_background_action<actions::hand_of_fate_t>( "hand_of_fate" );
  }

  // Trickster
  if ( talent.trickster.unseen_blade->ok() )
  {
    cooldowns.unseen_blade_icd->duration = talent.trickster.unseen_blade->internal_cooldown();
    active.trickster.unseen_blade = get_background_action<actions::unseen_blade_t>( "unseen_blade" );
  }

  if ( talent.trickster.nimble_flurry->ok() )
  {
    active.trickster.nimble_flurry = get_background_action<actions::nimble_flurry_t>( "nimble_flurry" );
  }
}

// rogue_t::init_talents ====================================================

void rogue_t::init_talents()
{
  player_t::init_talents();
}

// rogue_t::init_gains ======================================================

void rogue_t::init_gains()
{
  player_t::init_gains();

  gains.legacy_deathly_shadows          = get_gain( "Deathly Shadows" );
  gains.ace_up_your_sleeve              = get_gain( "Ace Up Your Sleeve" );
  // BracketSim legacy compatibility: Battle for Azeroth Azerite traits. The
  // modern talents of the same name already own the unprefixed symbols, so the
  // Azerite versions are kept separate and labelled in the report.
  gains.legacy_ace_up_your_sleeve       = get_gain( "Ace Up Your Sleeve (Azerite)" );
  gains.legacy_shrouded_suffocation     = get_gain( "Shrouded Suffocation (Azerite)" );
  gains.legacy_the_first_dance          = get_gain( "The First Dance (Azerite)" );

  gains.adrenaline_rush                 = get_gain( "Adrenaline Rush" );
  gains.adrenaline_rush_expiry          = get_gain( "Adrenaline Rush (Expiry)" );
  gains.blade_rush                      = get_gain( "Blade Rush" );
  gains.darkest_night                   = get_gain( "Darkest Night" );
  gains.dashing_scoundrel               = get_gain( "Dashing Scoundrel" );
  gains.deal_fate                       = get_gain( "Deal Fate" );
  gains.energy_refund                   = get_gain( "Energy Refund" );
  gains.fatal_flourish                  = get_gain( "Fatal Flourish" );
  gains.flickering_steel                = get_gain( "Flickering Steel" );
  gains.gravedigger                     = get_gain( "Gravedigger" );
  gains.implacable                      = get_gain( "Implacable" );
  gains.improved_adrenaline_rush        = get_gain( "Improved Adrenaline Rush" );
  gains.improved_ambush                 = get_gain( "Improved Ambush" );
  gains.killing_spree                   = get_gain( "Killing Spree" );
  gains.master_of_shadows               = get_gain( "Master of Shadows" );
  gains.mid3_assassination_2pc          = get_gain( "Void Wave" );
  gains.mid3_outlaw_2pc                 = get_gain( "Void Bullet" );
  gains.poisoners_drive                 = get_gain( "Poisoner's Drive" );
  gains.premeditation                   = get_gain( "Premeditation" );
  gains.quick_draw                      = get_gain( "Quick Draw" );
  gains.relentless_strikes              = get_gain( "Relentless Strikes" );
  gains.rush_to_the_inevitable          = get_gain( "Rush to the Inevitable" );
  gains.roll_the_bones                  = get_gain( "Roll the Bones" );
  gains.ruthlessness                    = get_gain( "Ruthlessness" );
  gains.seal_fate                       = get_gain( "Seal Fate" );
  gains.shadow_blades                   = get_gain( "Shadow Blades" );
  gains.shadow_techniques               = get_gain( "Shadow Techniques" );
  gains.shadow_techniques_ancient_arts  = get_gain( "Shadow Techniques (Ancient Arts)" );
  gains.shrouded_suffocation            = get_gain( "Shrouded Suffocation" );
  gains.slice_and_dice                  = get_gain( "Slice and Dice" );
  gains.venomous_wounds                 = get_gain( "Venomous Vim" );
  gains.venomous_wounds_death           = get_gain( "Venomous Vim (Death)" );
}

// rogue_t::init_procs ======================================================

void rogue_t::init_procs()
{
  player_t::init_procs();

  // Roll the Bones Procs, two loops for display purposes in the HTML report
  auto roll_the_bones = static_cast<buffs::roll_the_bones_t*>( buffs.roll_the_bones );
  for ( size_t i = 0; i < roll_the_bones->buffs.size(); i++ )
  {
    roll_the_bones->procs[ i ] = get_proc( fmt::format( "Roll the Bones: {}", roll_the_bones->buffs[ i ]->name_str ) );
  }
  for ( size_t i = 0; i < roll_the_bones->buffs.size(); i++ )
  {
    roll_the_bones->loss_procs[ i ] = get_proc( "Roll the Bones Lost: " + roll_the_bones->buffs[ i ]->name_str );
  }

  procs.invigorating_shadowdust               = get_proc( "Invigorating Shadowdust" );
  procs.duskwalkers_patch                     = get_proc( "Duskwalker's Patch" );
  procs.supercharger_wasted                   = get_proc( "Supercharger Wasted" );

  procs.weaponmaster                          = get_proc( "Weaponmaster" );

  procs.amplifying_poison_consumed            = get_proc( "Amplifying Poison Consumed" );
  procs.rapid_injection_applied               = get_proc( "Rapid Injection Applied" );

  procs.controlled_chaos                      = get_proc( "Controlled Chaos" );

  procs.legacy_count_the_odds                 = get_proc( "Count the Odds" );
  procs.legacy_count_the_odds_capped          = get_proc( "Count the Odds Capped" );
}

// rogue_t::init_scaling ====================================================

void rogue_t::init_scaling()
{
  player_t::init_scaling();

  scaling -> enable( STAT_WEAPON_OFFHAND_DPS );
  scaling -> disable( STAT_STRENGTH );

  // Break out early if scaling is disabled on this player, or there's no
  // scaling stat
  if ( ! scale_player || sim -> scaling -> scale_stat == STAT_NONE )
  {
    return;
  }

  // If weapon swapping is used, adjust the weapon_t object damage values in the weapon state
  // information if this simulator is scaling the corresponding weapon DPS (main or offhand). This
  // is necessary, as weapon swapping overwrites player_t::main_hand_weapon and
  // player_t::ofF_hand_weapon, which is where player_t::init_scaling originally injects the
  // increased scaling value.
  if ( sim -> scaling -> scale_stat == STAT_WEAPON_DPS &&
       weapon_data[ WEAPON_MAIN_HAND ].secondary_weapon_data.active() )
  {
    double v = sim -> scaling -> scale_value;
    double pvalue = weapon_data[ WEAPON_MAIN_HAND ].weapon_data[ WEAPON_PRIMARY ].swing_time.total_seconds() * v;
    double svalue = weapon_data[ WEAPON_MAIN_HAND ].weapon_data[ WEAPON_SECONDARY ].swing_time.total_seconds() * v;

    weapon_data[ WEAPON_MAIN_HAND ].weapon_data[ WEAPON_PRIMARY ].damage += pvalue;
    weapon_data[ WEAPON_MAIN_HAND ].weapon_data[ WEAPON_PRIMARY ].min_dmg += pvalue;
    weapon_data[ WEAPON_MAIN_HAND ].weapon_data[ WEAPON_PRIMARY ].max_dmg += pvalue;

    weapon_data[ WEAPON_MAIN_HAND ].weapon_data[ WEAPON_SECONDARY ].damage += svalue;
    weapon_data[ WEAPON_MAIN_HAND ].weapon_data[ WEAPON_SECONDARY ].min_dmg += svalue;
    weapon_data[ WEAPON_MAIN_HAND ].weapon_data[ WEAPON_SECONDARY ].max_dmg += svalue;
  }

  if ( sim -> scaling -> scale_stat == STAT_WEAPON_OFFHAND_DPS &&
       weapon_data[ WEAPON_OFF_HAND ].secondary_weapon_data.active() )
  {
    double v = sim -> scaling -> scale_value;
    double pvalue = weapon_data[ WEAPON_OFF_HAND ].weapon_data[ WEAPON_PRIMARY ].swing_time.total_seconds() * v;
    double svalue = weapon_data[ WEAPON_OFF_HAND ].weapon_data[ WEAPON_SECONDARY ].swing_time.total_seconds() * v;

    weapon_data[ WEAPON_OFF_HAND ].weapon_data[ WEAPON_PRIMARY ].damage += pvalue;
    weapon_data[ WEAPON_OFF_HAND ].weapon_data[ WEAPON_PRIMARY ].min_dmg += pvalue;
    weapon_data[ WEAPON_OFF_HAND ].weapon_data[ WEAPON_PRIMARY ].max_dmg += pvalue;

    weapon_data[ WEAPON_OFF_HAND ].weapon_data[ WEAPON_SECONDARY ].damage += svalue;
    weapon_data[ WEAPON_OFF_HAND ].weapon_data[ WEAPON_SECONDARY ].min_dmg += svalue;
    weapon_data[ WEAPON_OFF_HAND ].weapon_data[ WEAPON_SECONDARY ].max_dmg += svalue;
  }
}

// rogue_t::init_resources =================================================

void rogue_t::init_resources( bool force )
{
  player_t::init_resources( force );

  if ( options.initial_combo_points > 0.0 )
    resources.current[ RESOURCE_COMBO_POINT ] = options.initial_combo_points;
}

// rogue_t::init_buffs ======================================================

void rogue_t::create_buffs()
{
  player_t::create_buffs();

  if ( auto talisman = find_item_by_id( 32492 ) )
    bracketsim_exploit_weakness = make_buff<stat_buff_t>( this, "exploit_weakness", find_spell( 40461 ), talisman );

  // Baseline ===============================================================
  // Shared

  buffs.feint = make_buff( this, "feint", spell.feint )
    ->set_cooldown( timespan_t::zero() )
    ->set_duration( spell.feint->duration() );

  buffs.shadowstep = make_buff( this, "shadowstep", spell.shadowstep_buff )
    ->set_cooldown( timespan_t::zero() )
    ->set_default_value_from_effect_type( A_MOD_INCREASE_SPEED )
    ->add_invalidate( CACHE_RUN_SPEED );

  buffs.sprint = make_buff( this, "sprint", spell.sprint )
    ->set_cooldown( timespan_t::zero() )
    ->set_default_value_from_effect_type( A_MOD_INCREASE_SPEED )
    ->add_invalidate( CACHE_RUN_SPEED );

  buffs.slice_and_dice = new buffs::slice_and_dice_t( this );

  const spell_data_t* master_assassins_mark = legendary.master_assassins_mark ?
    find_spell( 340094 ) : spell_data_t::not_found();
  buffs.master_assassins_mark = make_buff( this, "master_assassins_mark", master_assassins_mark )
    ->set_default_value_from_effect_type( A_ADD_FLAT_MODIFIER, P_CRIT )
    ->set_duration( timespan_t::from_seconds( find_spell( 340076 )->effectN( 1 ).base_value() ) )
    ->set_trigger_spell( find_spell( 340076 ) );
  buffs.master_assassins_mark_aura = make_buff( this, "master_assassins_mark_aura", master_assassins_mark )
    ->set_default_value_from_effect_type( A_ADD_FLAT_MODIFIER, P_CRIT )
    ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT )
    ->set_duration( sim->max_time / 2 )
    ->set_stack_change_callback( [ this ]( buff_t*, int, int new_ ) {
      if ( new_ == 0 )
        buffs.master_assassins_mark->trigger();
      else
        buffs.master_assassins_mark->expire();
    } );

  // BracketSim legacy compatibility: Battle for Azeroth Azerite trait buffs.
  buffs.blade_in_the_shadows     = make_buff( this, "blade_in_the_shadows", find_spell( 279754 ) )
    ->set_trigger_spell( azerite.blade_in_the_shadows.spell_ref().effectN( 1 ).trigger() )
    ->set_default_value( azerite.blade_in_the_shadows.value() );
  buffs.brigands_blitz           = make_buff<stat_buff_t>( this, "brigands_blitz", find_spell( 277724 ) )
    ->add_stat( STAT_HASTE_RATING, azerite.brigands_blitz.value() )
    ->set_refresh_behavior( buff_refresh_behavior::DURATION );
  buffs.brigands_blitz_driver    = make_buff( this, "brigands_blitz_driver", find_spell( 277725 ) )
    ->set_trigger_spell( azerite.brigands_blitz.spell_ref().effectN( 1 ).trigger() )
    ->set_quiet( true )
    ->set_tick_callback( [ this ]( buff_t*, int, timespan_t ) { buffs.brigands_blitz->trigger(); } );
  buffs.deadshot                 = make_buff( this, "deadshot", find_spell( 272940 ) )
    ->set_trigger_spell( azerite.deadshot.spell_ref().effectN( 1 ).trigger() )
    ->set_default_value( azerite.deadshot.value() );
  buffs.double_dose              = make_buff( this, "double_dose", find_spell( 273009 ) )
    ->set_quiet( true );
  buffs.keep_your_wits_about_you = make_buff( this, "keep_your_wits_about_you", find_spell( 288988 ) )
    ->set_trigger_spell( azerite.keep_your_wits_about_you.spell_ref().effectN( 1 ).trigger() )
    ->set_default_value( find_spell( 288988 )->effectN( 1 ).percent() );
  buffs.nights_vengeance         = make_buff( this, "nights_vengeance", find_spell( 273424 ) )
    ->set_trigger_spell( azerite.nights_vengeance.spell_ref().effectN( 1 ).trigger() )
    ->set_default_value( azerite.nights_vengeance.value() );
  buffs.nothing_personal         = make_buff( this, "nothing_personal", find_spell( 289467 ) )
    ->set_trigger_spell( azerite.nothing_personal.spell_ref().effectN( 1 ).trigger() )
    ->set_affects_regen( true )
    ->set_default_value( find_spell( 289467 )->effectN( 2 ).base_value() / 5.0 );
  buffs.paradise_lost            = make_buff<stat_buff_t>( this, "paradise_lost", find_spell( 278962 ) )
    ->add_stat( STAT_AGILITY, azerite.paradise_lost.value() )
    ->set_refresh_behavior( buff_refresh_behavior::DURATION );
  buffs.perforate                = make_buff( this, "perforate", find_spell( 277720 ) )
    ->set_trigger_spell( azerite.perforate.spell_ref().effectN( 1 ).trigger() )
    ->set_default_value( azerite.perforate.value() );
  // "you gain $s6 use of any Stealth ability for $347037d" (328305 effect 6 = 1).
  buffs.legacy_sepsis_stealth = make_buff( this, "sepsis_buff", find_spell( 347037 ) )
                                    ->set_cooldown( 0_ms )
                                    ->set_initial_stack( std::max( 1, as<int>( find_spell( 328305 )->effectN( 6 ).base_value() ) ) );
  buffs.legacy_scent_of_blood    = make_buff<stat_buff_t>( this, "legacy_scent_of_blood", find_spell( 277731 ) )
    ->add_stat( STAT_AGILITY, azerite.scent_of_blood.value() )
    ->set_duration( timespan_t::zero() ); // Infinite aura
  buffs.snake_eyes               = make_buff( this, "snake_eyes", find_spell( 275863 ) )
    ->set_trigger_spell( azerite.snake_eyes.spell_ref().effectN( 1 ).trigger() )
    ->set_default_value( azerite.snake_eyes.value() );
  buffs.legacy_the_first_dance   = make_buff<stat_buff_t>( this, "legacy_the_first_dance", find_spell( 278981 ) )
    ->add_stat( STAT_HASTE_RATING, azerite.the_first_dance.value() );
  // Counts the poison procs from one Mutilate; two means both daggers landed one.
  buffs.legacy_double_dose        = make_buff( this, "legacy_double_dose", find_spell( 273009 ) )
    ->set_quiet( true )
    ->set_max_stack( 2 )
    ->set_duration( timespan_t::zero() );

  buffs.stealth = new buffs::stealth_t( this );
  buffs.vanish = new buffs::vanish_t( this );

  // BracketSim legacy compatibility: second wave of Shadowlands runeforges.
  // 25 Nov 2026 audit #46: 350964 (20%, 15 s) is Subtlety's; Assassination and Outlaw get 341202 (15%, 12 s) -
  // 9.2.7 sc_rogue.cpp:8802-8807.
  buffs.legacy_deathly_shadows =
      make_buff<damage_buff_t>( this, "legacy_deathly_shadows",
                                find_spell( specialization() == ROGUE_SUBTLETY ? 350964 : 341202 ) );
  buffs.legacy_deathly_shadows->set_chance( legendary.deathly_shadows ? 1.0 : 0.0 );

  // 25 Nov 2026 audit #48: Shadowlands' Echoing Reprimand - one 45 s buff per combo point count (2, 3, 4, 5); a
  // finisher spending exactly that many counts as 7 (9.2.7 sc_rogue.cpp:838-850, 8740-8757).
  buffs.legacy_echoing_reprimand.clear();
  {
    const std::array<std::pair<unsigned, int>, 4> er = { { { 323558, 2 }, { 323559, 3 }, { 323560, 4 }, { 354838, 5 } } };
    for ( const auto& e : er )
      buffs.legacy_echoing_reprimand.push_back(
          make_buff( this, fmt::format( "echoing_reprimand_{}", e.second ),
                     legacy_covenant.echoing_reprimand->ok() ? find_spell( e.first ) : spell_data_t::not_found() )
              ->set_max_stack( 1 )
              ->set_default_value( e.second ) );
  }
  buffs.legacy_finality_eviscerate =
      make_buff<damage_buff_t>( this, "legacy_finality_eviscerate", find_spell( 340600 ) );
  buffs.legacy_finality_eviscerate->set_chance( legendary.finality ? 1.0 : 0.0 );
  buffs.legacy_finality_rupture = make_buff( this, "legacy_finality_rupture", find_spell( 340601 ) )
                                      ->set_default_value_from_effect( 1 )
                                      ->set_chance( legendary.finality ? 1.0 : 0.0 );
  buffs.legacy_finality_black_powder =
      make_buff<damage_buff_t>( this, "legacy_finality_black_powder", find_spell( 340603 ) );
  buffs.legacy_finality_black_powder->set_chance( legendary.finality ? 1.0 : 0.0 );
  // The legendary's own crit bonus; the energy half rides the poison crits.
  buffs.legacy_dashing_scoundrel =
      make_buff( this, "legacy_dashing_scoundrel", find_spell( 340081 ) )
          ->set_default_value( find_spell( 340081 )->effectN( 1 ).percent() )
          ->set_duration( find_spell( 32645 )->duration() )
          ->set_chance( legendary.dashing_scoundrel ? 1.0 : 0.0 );

  // Perforated Veins (conduit 248): Wowhead 341572 - 12 sec, 6 stacks, the conduit's value per stack.
  buffs.legacy_perforated_veins = make_buff( this, "legacy_perforated_veins" )
                                      ->set_max_stack( 6 )
                                      ->set_duration( 12_s )
                                      ->set_default_value( legacy_conduits.percent( 248 ) )
                                      ->set_chance( legacy_conduits.has( 248 ) ? 1.0 : 0.0 );

  // Assassination ==========================================================

  buffs.envenom = make_buff( this, "envenom", spec.envenom )
    ->set_default_value_from_effect_type( A_ADD_FLAT_MODIFIER, P_PROC_CHANCE )
    ->set_duration( timespan_t::min() )
    ->disable_ticking( true )
    ->set_refresh_behavior( buff_refresh_behavior::DURATION )
    ->set_stack_change_callback( [ this ]( buff_t*, int, int new_ ) {
      if ( new_ == 0 )
      {
        if( talent.assassination.inspiring_strike->ok() )
          buffs.inspiring_strike->expire();
        if ( set_bonuses.mid2_assassination_2pc->ok() )
          buffs.mid2_assassination_2pc->expire();
      }
    } );

  // Outlaw =================================================================

  buffs.between_the_eyes = make_buff<damage_buff_t>( this, "between_the_eyes", spec.between_the_eyes, false )
    ->set_direct_mod( spec.between_the_eyes, 2 )
    ->set_periodic_mod( spec.between_the_eyes, 3 );
  buffs.between_the_eyes
    ->set_cooldown( timespan_t::zero() )
    ->set_stack_behavior( buff_stack_behavior::ASYNCHRONOUS )
    ->set_activated( true );

  // BracketSim legacy compatibility: Flagellation's own effect 3 is the 1% haste
  // each stack is worth; the stacks come from combo points spent.
  buffs.legacy_flagellation =
      make_buff( this, "flagellation", legacy_covenant.flagellation )
          // The spell's 90s cooldown belongs to the ability, not the buff. Left
          // on the buff it becomes a second gate, and Obedience's cooldown
          // reduction then makes the ability fire while the buff still refuses.
          ->set_cooldown( timespan_t::zero() )
          ->set_default_value_from_effect( 3, 0.01 )
          ->set_pct_buff_type( STAT_PCT_BUFF_HASTE )
          // 11 Nov 2026 (stack audit): effect 4 is a 1 sec Periodic Dummy; left on,
          // every tick added a stack of Haste. Shadowlands sets no period, as here.
          ->set_period( 0_ms )
          // 25 Dec 2026: Lashing Scars triggers the buff again while it is up. Shadowlands disables the refresh; without
          // it the refresh rule of the removed 1 sec tick was used and the sim crashed.
          ->set_refresh_behavior( buff_refresh_behavior::DISABLED )
          ->set_chance( legacy_covenant.flagellation->ok() ? 1.0 : 0.0 );

  // Audit 4 (11 Nov 2026): "persisting 12 sec after their torment fades" (323654's text, buff 345569). Shadowlands:
  // when Flagellation's buff ends, the same stacks carry on for 12 sec at 1% Haste each. With Obedience both also
  // give Versatility (composite_damage_versatility).
  buffs.legacy_flagellation_persist =
      make_buff( this, "flagellation_persist", legacy_covenant.flagellation->ok() ? find_spell( 345569 ) : spell_data_t::not_found() )
          ->set_default_value( 0.01 )
          ->set_pct_buff_type( STAT_PCT_BUFF_HASTE )
          ->add_invalidate( CACHE_VERSATILITY )
          ->set_chance( legacy_covenant.flagellation->ok() ? 1.0 : 0.0 );
  buffs.legacy_flagellation->add_invalidate( CACHE_VERSATILITY );
  buffs.legacy_flagellation->set_stack_change_callback( [ this ]( buff_t*, int old_, int new_ ) {
    if ( new_ == 0 && old_ > 0 )
      buffs.legacy_flagellation_persist->trigger( old_ );
  } );

  buffs.adrenaline_rush = new buffs::adrenaline_rush_t( this );
  buffs.blade_flurry = new buffs::blade_flurry_t( this );

  buffs.blade_rush = make_buff( this, "blade_rush", spec.blade_rush_energize )
    ->set_default_value_from_effect_type( A_PERIODIC_ENERGIZE )
    ->set_tick_callback( [ this ]( buff_t* b, int, timespan_t ) {
      resource_gain( RESOURCE_ENERGY, b->check_value(), gains.blade_rush );
    } );

  buffs.deadly_pursuit = make_buff( this, "deadly_pursuit", spec.deadly_pursuit_buff )
    ->set_expire_callback( [ this ]( buff_t*, double, timespan_t d ) {
      if( d == 0_s )
      {
        buffs.deadly_pursuit_cdr->trigger();
      }
    } );

  buffs.deadly_pursuit_cdr = make_buff( this, "deadly_pursuit_cdr", spec.deadly_pursuit_cdr_buff )
    ->set_stack_change_callback( [ this ]( buff_t*, int, int ) {
      range::for_each( deadly_pursuit_cooldowns, []( cooldown_t* cd ) {
        cd->adjust_recharge_multiplier();
      } );
    } );

  // Hidden tracker buff for CP spent, doesn't exist in-game just for SimC tracking
  buffs.deadly_pursuit_tracker = make_buff( this, "deadly_pursuit_tracker", spec.deadly_pursuit_buff );
  if ( talent.outlaw.deadly_pursuit->ok() )
  {
    buffs.deadly_pursuit_tracker
      ->set_proc_callbacks( false )
      ->set_max_stack( as<int>( talent.outlaw.deadly_pursuit->effectN( 1 ).base_value() ) )
      ->set_expire_at_max_stack( true )
      ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT )
      ->set_duration( sim->max_time / 2 )
      ->set_expire_callback( [ this ]( buff_t* b, double stack, timespan_t ) {
        if ( b && stack == b->max_stack() )
        {
          buffs.deadly_pursuit->trigger();
        }
      } );
  }

  buffs.opportunity = make_buff( this, "opportunity", spec.opportunity_buff )
    ->set_default_value_from_effect_type( A_ADD_PCT_MODIFIER, P_GENERIC );

  buffs.zero_in = make_buff<damage_buff_t>( this, "zero_in", spec.zero_in_buff );

  // Gravedigger 3
  buffs.palmed_bullets = make_buff( this, "palmed_bullets", spec.palmed_bullets_buff );
  if ( spec.palmed_bullets_buff->ok() )
  {
    buffs.palmed_bullets
      ->set_stack_change_callback( [ this ]( buff_t*, int, int new_ ) {
        if ( new_ == spec.palmed_bullets_buff->effectN( 1 ).misc_value2() )
        {
          buffs.gravedigger->trigger();
        }
      } );
  }

  buffs.gravedigger = make_buff( this, "gravedigger", spec.gravedigger_buff )
    ->set_default_value_from_effect_type( A_ADD_PCT_MODIFIER, P_RESOURCE_COST_1 );

  // Roll the Bones Buffs
  buffs.one_of_a_kind = make_buff( this, "one_of_a_kind", spec.one_of_a_kind );
  buffs.double_trouble = make_buff<damage_buff_t>( this, "double_trouble", spec.double_trouble );
  buffs.triple_threat = make_buff<damage_buff_t>( this, "triple_threat", spec.triple_threat );
  buffs.jackpot = make_buff<damage_buff_t>( this, "jackpot", spec.jackpot );
  buffs.jackpot->set_default_value_from_effect_type( A_MOD_ALL_CRIT_CHANCE )
    ->set_pct_buff_type( STAT_PCT_BUFF_CRIT );

  buffs.roll_the_bones = new buffs::roll_the_bones_t( this );

  // BracketSim legacy compatibility: Deeper Daggers (conduit 245): "Eviscerate
  // and Black Powder increase your Shadow damage dealt by X% for 8 sec".
  // Spell 341550 is NOT in Midnight's data (spell_query finds nothing), so the
  // old damage_buff_t built from it had no affected spells and a garbage value
  // and did nothing (audit 3 C1, 11 Nov 2026). It is now a plain buff carrying
  // the rank value, read as a player Shadow damage multiplier in
  // rogue_t::composite_player_multiplier (and by hand for Shadow Blades).
  buffs.legacy_deeper_daggers = make_buff( this, "deeper_daggers" )
    ->set_duration( 8_s )
    ->set_default_value( legacy_conduits.percent( 245 ) )
    ->set_chance( legacy_conduits.has( 245 ) ? 1.0 : 0.0 )
    ->add_invalidate( CACHE_PLAYER_DAMAGE_MULTIPLIER );

  // BracketSim legacy compatibility: original Shadowlands Outlaw
  // Runecarving effects, enabled only by their exact item bonus IDs.
  buffs.concealed_blunderbuss = make_buff( this, "concealed_blunderbuss", find_spell( 340587 ) )
    ->set_chance( legendary.concealed_blunderbuss ? find_spell( 340088 )->effectN( 1 ).percent() : 0.0 )
    ->set_default_value( find_spell( 340088 )->effectN( 2 ).base_value() )
    ->set_trigger_spell( find_spell( 340088 ) );

  buffs.greenskins_wickers = make_buff( this, "greenskins_wickers", find_spell( 340573 ) )
    ->set_default_value_from_effect_type( A_ADD_PCT_MODIFIER, P_GENERIC )
    ->set_chance( legendary.greenskins_wickers )
    ->set_trigger_spell( find_spell( 340085 ) );

  buffs.guile_charm_insight_1 = make_buff( this, "shallow_insight", find_spell( 340582 ) )
    ->set_default_value_from_effect( 1 )
    ->set_chance( legendary.guile_charm )
    ->add_invalidate( CACHE_PLAYER_DAMAGE_MULTIPLIER )
    ->set_stack_change_callback( [ this ]( buff_t*, int, int ) {
      legendary.guile_charm_counter = 0;
    } );
  buffs.guile_charm_insight_2 = make_buff( this, "moderate_insight", find_spell( 340583 ) )
    ->set_default_value_from_effect( 1 )
    ->set_chance( legendary.guile_charm )
    ->add_invalidate( CACHE_PLAYER_DAMAGE_MULTIPLIER )
    ->set_stack_change_callback( [ this ]( buff_t*, int, int ) {
      buffs.guile_charm_insight_1->expire();
      legendary.guile_charm_counter = 0;
    } );
  buffs.guile_charm_insight_3 = make_buff( this, "deep_insight", find_spell( 340584 ) )
    ->set_default_value_from_effect( 1 )
    ->set_chance( legendary.guile_charm )
    ->add_invalidate( CACHE_PLAYER_DAMAGE_MULTIPLIER )
    ->set_stack_change_callback( [ this ]( buff_t*, int, int ) {
      buffs.guile_charm_insight_2->expire();
      legendary.guile_charm_counter = 0;
    } );

  // Subtlety ===============================================================

  buffs.ancient_arts = make_buff( this, "ancient_arts", spec.ancient_arts_buff );

  buffs.find_weakness = make_buff( this, "find_weakness", spec.find_weakness_buff )
    ->set_default_value_from_effect_type( A_MOD_TARGET_ARMOR_PCT );

  buffs.shadow_blades = make_buff( this, "shadow_blades",
                                   ( !talent.subtlety.shadow_blades->ok() && legendary.toxic_onslaught )
                                       ? find_spell( 121471 ) : talent.subtlety.shadow_blades.spell() )
    ->set_default_value_from_effect( 1 ) // Bonus Damage%
    ->set_cooldown( timespan_t::zero() )
    ->set_stack_change_callback( [ this ]( buff_t*, int, int new_ ) {
      if ( new_ == 0 )
      {
        buffs.lingering_darkness->trigger();
        buffs.lingering_darkness_dark_brew->trigger();
      }
    } );

  buffs.shadow_dance = new buffs::shadow_dance_t( this );
  if ( talent.subtlety.warning_signs->ok() )
  {
    buffs.shadow_dance->add_invalidate( CACHE_AUTO_ATTACK_SPEED );
  }

  // Talents ================================================================
  // Shared

  buffs.acrobatic_strikes = make_buff<damage_buff_t>( this, "acrobatic_strikes", spec.acrobatic_strikes_buff );
  buffs.acrobatic_strikes->set_default_value_from_effect_type( A_MOD_SPEED_ALWAYS );

  buffs.cold_blood = make_buff<damage_buff_t>( this, "cold_blood", spell.cold_blood_buff );
  buffs.cold_blood
    ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT )
    ->set_duration( sim->max_time / 2 );
  if ( talent.rogue.cold_blooded_killer->ok() )
  {
    buffs.cold_blood->set_internal_cooldown( talent.rogue.cold_blooded_killer->internal_cooldown() );
  }

  buffs.echoing_reprimand = make_buff( this, "echoing_reprimand", spell.echoing_reprimand_buff );

  buffs.subterfuge = new buffs::subterfuge_t( this );

  buffs.supercharger.clear();
  std::array<unsigned int, 7> supercharger_ids = { 470398, 470406, 470409, 470412, 470414, 470415, 470416 };
  for ( size_t i = 0; i < supercharger_ids.size(); i++ )
  {
    // BracketSim legacy compatibility: legacy Echoing Reprimand charges these
    // same buffs, so they have to exist for a rogue who took the covenant and
    // not the talent. Built from not_found() they can never trigger, and the
    // Animacharged combo point silently does nothing.
    bool have = talent.rogue.supercharger->ok() || legacy_covenant.echoing_reprimand->ok();
    buffs.supercharger.emplace_back( make_buff( this, fmt::format( "supercharge_{}", i + 1 ), have ?
                                                find_spell( supercharger_ids[ i ] ) : spell_data_t::not_found() )
                                     ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT ) );
  }

  // Hero
  // Deathstalker

  buffs.darkest_night = make_buff( this, "darkest_night", spell.darkest_night_buff );

  buffs.unshakeable_drive = make_buff<damage_buff_t>( this, "unshakeable_drive", spell.unshakeable_drive_buff, false )
    ->set_is_stacking_mod( false );
  if ( spell.unshakeable_drive_buff->ok() )
  {
    // Use the 50% modifier as the "generic" version of this buff, Shadowstrike has a lower buff in effect 2
    buffs.unshakeable_drive->set_direct_mod( spell.unshakeable_drive_buff, 1 );
  }

  buffs.lingering_darkness = make_buff<damage_buff_t>( this, "lingering_darkness", spell.lingering_darkness_buff, false );
  buffs.lingering_darkness_dark_brew = make_buff<damage_buff_t>( this, "lingering_darkness_dark_brew", spell.lingering_darkness_buff, false );
  if ( spell.lingering_darkness_buff->ok() )
  {
    // Server-side conditional auras
    if ( specialization() == ROGUE_ASSASSINATION )
    {
      buffs.lingering_darkness->set_direct_mod( spell.lingering_darkness_buff, 1 );
      buffs.lingering_darkness->set_periodic_mod( spell.lingering_darkness_buff, 3 );
    }
    else
    {
      buffs.lingering_darkness->set_direct_mod( spell.lingering_darkness_buff, 2 );
      buffs.lingering_darkness->set_periodic_mod( spell.lingering_darkness_buff, 4 );
      buffs.lingering_darkness->direct_mod.labels.push_back( spell.lingering_darkness_buff->effectN( 7 ).misc_value2() );
      
      // Lingering Darkness buff modifies the passive damage effect of Dark Brew which then modifies poison damage
      // This is handled as a distinct buff to make implementation more straightforward
      // As this is additive with Deeper Daggers on the same effect, that needs to be reversed due to this being a buff
      if ( talent.subtlety.dark_brew->ok() )
      {
        buffs.lingering_darkness_dark_brew->set_direct_mod( talent.subtlety.dark_brew, 4,
                                                            ( spell.lingering_darkness_buff->effectN( 5 ).percent() /
                                                              ( 1.0 + talent.subtlety.deeper_daggers->effectN( 5 ).percent() ) ) );

        buffs.lingering_darkness_dark_brew->set_periodic_mod( talent.subtlety.dark_brew, 5,
                                                              ( spell.lingering_darkness_buff->effectN( 6 ).percent() /
                                                                ( 1.0 + talent.subtlety.deeper_daggers->effectN( 6 ).percent() ) ) );
      }
    }
  }

  buffs.momentum_of_despair = make_buff<damage_buff_t>( this, "momentum_of_despair", spell.momentum_of_despair_buff );

  buffs.symbolic_victory = make_buff<damage_buff_t>( this, "symbolic_victory", spell.symbolic_victory_buff, false );
  if ( spell.symbolic_victory_buff->ok() && specialization() == ROGUE_ASSASSINATION )
  {
    buffs.symbolic_victory
      ->set_direct_mod( spell.symbolic_victory_buff, 1 )
      ->set_initial_stack_to_max_stack();
  }
  else if ( spell.symbolic_victory_buff->ok() && specialization() == ROGUE_SUBTLETY )
  {
    buffs.symbolic_victory->set_direct_mod( spell.symbolic_victory_buff, 2 );
  } 

  // Fatebound

  // MIDNIGHT TODO: Use actual spell 1249093
  buffs.fatebound_coin_flips = make_buff( this, "fatebound_coin_flips", talent.fatebound.lucky_coin )
    ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT )
    ->set_duration( sim->max_time / 2 ); // Flip buff persists even if actual coins expire from duration

  if ( talent.fatebound.lucky_coin->ok() )
  {
    buffs.fatebound_coin_flips
      ->set_max_stack( as<int>( talent.fatebound.lucky_coin->effectN( 1 ).base_value() ) )
      ->set_expire_at_max_stack( true )
      ->set_expire_callback( [ this ]( buff_t* b, double stack, timespan_t ) {
        if ( b && stack == b->max_stack() )
        {
          // 2026-05-02 -- Lucky Coin buff application is delayed due to projectile animation
          // Logs show this causes tracker stacks to get cleared again if they proc during the delay
          make_event( sim, 1.2_s, [ this ] {
            buffs.fatebound_lucky_coin->trigger();
            buffs.fatebound_coin_flips->expire();
          } );
        }
      } );
  }

  buffs.fatebound_coin_heads = make_buff<damage_buff_t>( this, "fatebound_coin_heads", spell.fatebound_coin_heads_buff, false );
  if ( spell.fatebound_coin_heads_buff->ok() )
  {
    // Combine the 2% per additional stack buff (which we use as the stacking base buff) and 8% from initial stack buff
    // Ravenholdt Mint brings the initial value to 12%
    // As of Midnight, the initial value is scripted
    double initial_value = spell.fatebound_coin_heads_buff->effectN( 4 ).percent() + talent.fatebound.ravenholdt_mint->effectN( 1 ).percent();
    buffs.fatebound_coin_heads->set_direct_mod( spell.fatebound_coin_heads_buff, 1, spell.fatebound_coin_heads_buff->effectN( 1 ).percent(),
                                                1.0 + initial_value );
    buffs.fatebound_coin_heads->set_periodic_mod( spell.fatebound_coin_heads_buff, 2, spell.fatebound_coin_heads_buff->effectN( 2 ).percent(),
                                                  1.0 + initial_value );
    buffs.fatebound_coin_heads->set_auto_attack_mod( spell.fatebound_coin_heads_buff, 3, spell.fatebound_coin_heads_buff->effectN( 3 ).percent(),
                                                     1.0 + initial_value );
  }

  buffs.fatebound_coin_heads
    ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT );

  buffs.fatebound_coin_tails = make_buff( this, "fatebound_coin_tails", spell.fatebound_coin_tails_buff )
    ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT );
  
  buffs.fatebound_lucky_coin = make_buff<stat_buff_t>( this, "fatebound_lucky_coin", spell.fatebound_lucky_coin_buff );
  buffs.fatebound_lucky_coin->set_default_value_from_effect_type( A_MOD_TOTAL_STAT_PERCENTAGE )
    ->set_pct_buff_type( STAT_PCT_BUFF_AGILITY )
    ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT );

  if ( talent.fatebound.lucky_coin->ok() )
  {
    // Lucky Coin bonuses to Fatebound Heads is scripted so dynamic buffs are manually set
    buffs.fatebound_coin_heads->direct_mod.dynamic_buff_multipliers.push_back(
        { buffs.fatebound_lucky_coin, spell.fatebound_lucky_coin_buff->effectN( 4 ).percent() } );
    buffs.fatebound_coin_heads->periodic_mod.dynamic_buff_multipliers.push_back(
        { buffs.fatebound_lucky_coin, spell.fatebound_lucky_coin_buff->effectN( 4 ).percent() } );
    buffs.fatebound_coin_heads->auto_attack_mod.dynamic_buff_multipliers.push_back(
        { buffs.fatebound_lucky_coin, spell.fatebound_lucky_coin_buff->effectN( 4 ).percent() } );
  }

  // Trickster

  buffs.cloud_cover = make_buff( this, "cloud_cover", spell.cloud_cover_buff );
  if ( talent.trickster.cloud_cover->ok() )
  {
    timespan_t extra_duration = specialization() == ROGUE_OUTLAW ?
      talent.trickster.cloud_cover->effectN( 1 ).time_value() :
      talent.trickster.cloud_cover->effectN( 2 ).time_value();
    buffs.cloud_cover->set_duration( spell.cloud_cover_buff->duration() + extra_duration );
    cooldowns.cloud_cover->base_duration = 1_ms; // Prevent refresh spam
  }

  // TOCHECK -- Find the proper buff spell someday? Still doesn't seem to exist...
  buffs.disorienting_strikes = make_buff( this, "disorienting_strikes", talent.trickster.disorienting_strikes );
  if ( talent.trickster.disorienting_strikes->ok() )
  {
    buffs.disorienting_strikes
      ->set_duration( timespan_t::zero() )
      ->set_max_stack( as<int>( talent.trickster.disorienting_strikes->effectN( 2 ).base_value() ) )
      ->set_initial_stack( as<int>( talent.trickster.disorienting_strikes->effectN( 2 ).base_value() ) )
      ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT );
  }

  buffs.escalating_blade = make_buff( this, "escalating_blade", spell.escalating_blade_buff );

  buffs.flawless_form = make_buff<damage_buff_t>( this, "flawless_form", spell.flawless_form_buff );

  buffs.unseen_blade_cd = make_buff( this, "unseen_blade_cooldown", spell.unseen_blade_buff )
    ->set_quiet( true );

  // Assassination

  buffs.improved_garrote = make_buff( this, "improved_garrote", spec.improved_garrote_buff )
    ->set_default_value_from_effect( 2 )
    ->add_invalidate( CACHE_PLAYER_DAMAGE_MULTIPLIER );
  buffs.improved_garrote_aura = make_buff( this, "improved_garrote_aura", spec.improved_garrote_buff )
    ->set_default_value_from_effect( 2 )
    ->add_invalidate( CACHE_PLAYER_DAMAGE_MULTIPLIER )
    ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT )
    ->set_duration( sim->max_time / 2 )
    ->set_stack_change_callback( [this]( buff_t*, int, int new_ ) {
      if ( new_ == 0 )
        buffs.improved_garrote->trigger();
      else
        buffs.improved_garrote->expire();
    } );

  buffs.blindside = make_buff( this, "blindside", spec.blindside_buff )
    ->set_default_value_from_effect_type( A_ADD_PCT_MODIFIER, P_RESOURCE_COST_1 );

  buffs.finish_the_job = make_buff<damage_buff_t>( this, "finish_the_job", spec.finish_the_job_buff );

  // Part of the Envenom buff in effects 8-10 but entirely scripted in-game, handle as a distinct buff in sims for tracking
  // Use the Envenom whitelists for the damage buff and sync up on trigger and expire
  buffs.inspiring_strike = make_buff<damage_buff_t>( this, "inspiring_strike", talent.assassination.inspiring_strike, false );
  buffs.inspiring_strike
    ->set_proc_callbacks( false )
    ->set_refresh_behavior( buff_refresh_behavior::DURATION );
  if ( talent.assassination.inspiring_strike->ok() )
  {
    const double talent_value = talent.assassination.inspiring_strike->effectN( 1 ).percent();
    buffs.inspiring_strike->set_direct_mod( spec.envenom, 8, talent_value );
    buffs.inspiring_strike->set_periodic_mod( spec.envenom, 9, talent_value );
    buffs.inspiring_strike->set_auto_attack_mod( spec.envenom, 10, talent_value );
  }

  buffs.kingsbane = make_buff<damage_buff_t>( this, "kingsbane", spec.kingsbane_buff );
  buffs.kingsbane->set_refresh_behavior( buff_refresh_behavior::DISABLED );
  
  buffs.regicides_reward = make_buff<stat_buff_t>( this, "regicides_reward", spec.regicides_reward_buff );
  buffs.regicides_reward->set_default_value_from_effect_type( A_HASTE_ALL )
    ->set_pct_buff_type( STAT_PCT_BUFF_HASTE )
    ->set_reverse( true )
    ->set_reverse_stack_count( 1 );

  buffs.scent_of_blood = make_buff( this, "scent_of_blood", spec.scent_of_blood_buff )
    ->set_default_value_from_effect_type( A_MOD_TOTAL_STAT_PERCENTAGE )
    ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT )
    ->set_duration( sim->max_time / 2 ) // Duration is 24s in spell data, but not enforced
    ->set_pct_buff_type( STAT_PCT_BUFF_AGILITY );

  // Outlaw

  buffs.audacity = make_buff( this, "audacity", spec.audacity_buff );

  buffs.killing_spree = make_buff( this, "killing_spree", talent.outlaw.killing_spree )
    ->set_cooldown( timespan_t::zero() )
    ->set_duration( talent.outlaw.killing_spree->duration() );

  buffs.loaded_dice = make_buff( this, "loaded_dice", talent.outlaw.loaded_dice->effectN( 1 ).trigger() );

  // Subtlety

  buffs.lingering_shadow = make_buff( this, "lingering_shadow", spec.lingering_shadow_buff )
    ->set_default_value( 1.0 )
    ->set_tick_zero( true )
    ->set_freeze_stacks( true )
    ->set_tick_callback( [this]( buff_t* b, int, timespan_t ) {
      // This is wonky and set up with a rolling partial stack reduction so it alternates per tick
      // Otherwise we could just use the normal set_reverse_stack_count() functionality
      double stack_reduction = b->max_stack() / talent.subtlety.lingering_shadow->effectN( 3 ).base_value();
      int target_stacks = as<int>( std::ceil( b->max_stack() - ( stack_reduction * b->current_tick ) ) ) - 1;
      make_event( sim, [ b, target_stacks ] { 
        b->decrement( b->check() - target_stacks ); 
      } );
    } );

  buffs.master_of_shadows = make_buff( this, "master_of_shadows", spec.master_of_shadows_buff )
    ->set_default_value_from_effect_type( A_PERIODIC_ENERGIZE )
    ->set_refresh_behavior( buff_refresh_behavior::DURATION )
    ->set_tick_callback( [ this ]( buff_t* b, int, timespan_t ) {
      resource_gain( RESOURCE_ENERGY, b->check_value(), gains.master_of_shadows );
    } )
    ->set_stack_change_callback( [ this ]( buff_t* b, int, int new_ ) {
      if ( new_ == 1 )
        resource_gain( RESOURCE_ENERGY, b->data().effectN( 2 ).resource(), gains.master_of_shadows );
    } );

  buffs.premeditation = make_buff( this, "premeditation", spec.premeditation_buff )
    ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT );

  buffs.shadow_focus = make_buff<damage_buff_t>( this, "shadow_focus", spec.shadow_focus_buff );
  buffs.shadow_focus
    ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT )
    ->set_duration( sim->max_time / 2 );

  buffs.shadow_techniques = make_buff( this, "shadow_techniques", spec.shadow_techniques_energize )
    ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT )
    ->set_duration( sim->max_time / 2 );
  buffs.shadow_techniques->reactable = true;

  buffs.shot_in_the_dark = make_buff( this, "shot_in_the_dark", spec.shot_in_the_dark_buff );

  buffs.silent_storm = make_buff<damage_buff_t>( this, "silent_storm", spec.silent_storm_buff );
  buffs.silent_storm
    ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT )
    ->set_duration( sim->max_time / 2 );

  buffs.secret_technique = make_buff( this, "secret_technique", spec.secret_technique )
    ->set_proc_callbacks( false )
    ->set_cooldown( timespan_t::zero() )
    ->set_quiet( true );

  buffs.the_first_dance = make_buff( this, "the_first_dance", spec.the_first_dance_buff )
    ->set_constant_behavior( buff_constant_behavior::NEVER_CONSTANT );

  buffs.the_rotten = make_buff<damage_buff_t>( this, "the_rotten", talent.subtlety.the_rotten->effectN( 1 ).trigger() )
    ->set_is_stacking_mod( false );
  if ( talent.subtlety.the_rotten->ok() )
  {
    // 2026-04-14 -- Initial stacks on the buff is set to 1, with trigger stacks in the talent spell data
    buffs.the_rotten->set_initial_stack( as<int>( talent.subtlety.the_rotten->effectN( 1 ).base_value() ) );
  }

  // Set Bonus Items ========================================================

  buffs.mid1_outlaw_4pc = make_buff<damage_buff_t>( this, "whirl_of_blades", set_bonuses.mid1_outlaw_4pc->effectN( 2 ).trigger() );

  // Part of the Envenom buff in effects 8-10 but entirely scripted in-game, handle as a distinct buff in sims for tracking
  // Use the Envenom whitelists for the damage buff and sync up on trigger and expire
  buffs.mid2_assassination_2pc = make_buff<damage_buff_t>( this, "mid2_assassination_2pc", set_bonuses.mid2_assassination_2pc, false );
  buffs.mid2_assassination_2pc
    ->set_quiet( true )
    ->set_proc_callbacks( false )
    ->set_refresh_behavior( buff_refresh_behavior::DURATION );
  if ( set_bonuses.mid2_assassination_2pc->ok() )
  {
    const double set_bonus_value = set_bonuses.mid2_assassination_2pc->effectN( 2 ).percent();
    buffs.mid2_assassination_2pc->set_direct_mod( spec.envenom, 8, set_bonus_value );
    buffs.mid2_assassination_2pc->set_periodic_mod( spec.envenom, 9, set_bonus_value );
    buffs.mid2_assassination_2pc->set_auto_attack_mod( spec.envenom, 10, set_bonus_value );
  }

  buffs.mid2_outlaw_4pc = make_buff_fallback( set_bonuses.mid2_outlaw_4pc->ok(), this, "fang_strike", spec.mid2_outlaw_4pc_buff )
    ->set_default_value_from_effect_type( A_ADD_PCT_MODIFIER, P_RESOURCE_COST_1 );

  if ( set_bonuses.mid2_outlaw_4pc->ok() )
  {
    buffs.mid2_outlaw_4pc->set_chance( set_bonuses.mid2_outlaw_4pc->effectN( 1 ).percent() );
  }

  buffs.mid3_outlaw_4pc = make_buff<damage_buff_t>( this, "void_infusion", spec.mid3_outlaw_4pc_buff );
  buffs.mid3_outlaw_4pc
    ->set_stack_behavior( buff_stack_behavior::ASYNCHRONOUS );

  buffs.mid3_subtlety_2pc = make_buff_fallback( set_bonuses.mid3_subtlety_2pc->ok(), this, "unveiled_secret", spec.mid3_subtlety_2pc_buff )
    ->set_stack_change_callback( [ this ]( buff_t*, int old, int cur ) {
      // Adjust the available temporary charge as done in the buff effect #1
      cooldowns.secret_technique->adjust_max_charges( cur - old );
    } );
}

// rogue_t::invalidate_cache =========================================

void rogue_t::invalidate_cache( cache_e c )
{
  player_t::invalidate_cache( c );

  switch ( c )
  {
    case CACHE_HASTE:
      if ( talent.rogue.swift_slasher->ok() && buffs.slice_and_dice->check() )
      {
        invalidate_cache( CACHE_AUTO_ATTACK_SPEED );
      }

      if ( buffs.shadow_dance->check() )
      {
        static_cast<buffs::shadow_dance_t*>( buffs.shadow_dance )->update_duration();
      }

      break;
    default:
      break;
  }
}

// rogue_t::create_options ==================================================

static bool do_parse_secondary_weapon( rogue_t* rogue, util::string_view value, slot_e slot )
{
  switch ( slot )
  {
    case SLOT_MAIN_HAND:
      rogue -> weapon_data[ WEAPON_MAIN_HAND ].secondary_weapon_data = item_t( rogue, value );
      rogue -> weapon_data[ WEAPON_MAIN_HAND ].secondary_weapon_data.slot = slot;
      break;
    case SLOT_OFF_HAND:
      rogue -> weapon_data[ WEAPON_OFF_HAND ].secondary_weapon_data = item_t( rogue, value );
      rogue -> weapon_data[ WEAPON_OFF_HAND ].secondary_weapon_data.slot = slot;
      break;
    default:
      break;
  }

  return true;
}

static bool parse_offhand_secondary( sim_t* sim, util::string_view /* name */, util::string_view value )
{
  rogue_t* rogue = static_cast<rogue_t*>( sim -> active_player );
  return do_parse_secondary_weapon( rogue, value, SLOT_OFF_HAND );
}

static bool parse_mainhand_secondary( sim_t* sim, util::string_view /* name */, util::string_view value )
{
  rogue_t* rogue = static_cast<rogue_t*>( sim -> active_player );
  return do_parse_secondary_weapon( rogue, value, SLOT_MAIN_HAND );
}

static bool parse_fixed_rtb_odds( sim_t* sim, util::string_view /* name */, util::string_view value )
{
  auto odds = util::string_split<util::string_view>( value, "," );
  if ( odds.size() != 6 )
  {
    sim->errorf( "%s: Expected 6 comma-separated values for 'fixed_rtb_odds'", sim->active_player->name() );
    return false;
  }

  std::vector<double> buff_chances;
  buff_chances.resize( 6, 0.0 );
  double sum = 0.0;
  for ( size_t i = 0; i < odds.size(); i++ )
  {
    buff_chances[ i ] = util::to_double( odds[ i ] );
    sum += buff_chances[ i ];
  }

  if ( sum != 100.0 )
  {
    sim->errorf( "Warning: %s: 'fixed_rtb_odds' adding up to %f instead of 100, re-scaling accordingly", sim->active_player->name(), sum );
    for ( size_t i = 0; i < odds.size(); i++ )
    {
      buff_chances[ i ] = buff_chances[ i ] / sum * 100.0;
    }
  }

  debug_cast<rogue_t*>( sim->active_player )->options.fixed_rtb_odds = buff_chances;
  return true;
}

void rogue_t::create_options()
{
  player_t::create_options();

  // Overload default options but with a default true value
  add_option( opt_bool( "ready_trigger", options.rogue_ready_trigger ) );

  add_option( opt_func( "off_hand_secondary", parse_offhand_secondary ) );
  add_option( opt_func( "main_hand_secondary", parse_mainhand_secondary ) );
  add_option( opt_int( "initial_combo_points", options.initial_combo_points ) );
  add_option( opt_int( "initial_shadow_techniques", options.initial_shadow_techniques, -1, 4 ) );
  add_option( opt_int( "initial_supercharged_cp", options.initial_supercharged_cp, 0, 2 ) );
  add_option( opt_int( "fixed_rtb", options.fixed_rtb, 0, 4 ) );
  add_option( opt_func( "fixed_rtb_odds", parse_fixed_rtb_odds ) );
  add_option( opt_bool( "priority_rotation", options.priority_rotation ) );
  add_option( opt_float( "the_first_dance_trigger_rate", options.the_first_dance_trigger_rate, 0, 1 ) );
  add_option( opt_string( "rogue.legacy_covenant", legacy_covenant.chosen ) );
  add_option( opt_string( "rogue.legacy_conduits", legacy_conduits.option ) );
  add_option( opt_bool( "rogue.legacy_shadowlands_enabled", options.legacy_shadowlands_enabled ) );
  add_option( opt_bool( "rogue.legacy_talent_overrides_legendary", options.legacy_talent_overrides_legendary ) );
}

// rogue_t::copy_from =======================================================

void rogue_t::copy_from( player_t* source )
{
  rogue_t* rogue = static_cast<rogue_t*>( source );
  player_t::copy_from( source );

  if ( !rogue->weapon_data[ WEAPON_MAIN_HAND ].secondary_weapon_data.options_str.empty() )
  {
    weapon_data[ WEAPON_MAIN_HAND ].secondary_weapon_data.options_str = \
      rogue->weapon_data[ WEAPON_MAIN_HAND ].secondary_weapon_data.options_str;
  }

  if ( !rogue->weapon_data[ WEAPON_OFF_HAND ].secondary_weapon_data.options_str.empty() )
  {
    weapon_data[ WEAPON_OFF_HAND ].secondary_weapon_data.options_str = \
      rogue->weapon_data[ WEAPON_OFF_HAND ].secondary_weapon_data.options_str;
  }

  options.initial_combo_points = rogue->options.initial_combo_points;
  options.initial_shadow_techniques = rogue->options.initial_shadow_techniques;
  options.initial_supercharged_cp = rogue->options.initial_supercharged_cp;

  options.fixed_rtb = rogue->options.fixed_rtb;
  options.fixed_rtb_odds = rogue->options.fixed_rtb_odds;
  options.rogue_ready_trigger = rogue->options.rogue_ready_trigger;
  options.priority_rotation = rogue->options.priority_rotation;

  options.the_first_dance_trigger_rate = rogue->options.the_first_dance_trigger_rate;
  options.legacy_shadowlands_enabled = rogue->options.legacy_shadowlands_enabled;
  options.legacy_talent_overrides_legendary = rogue->options.legacy_talent_overrides_legendary;
}

// rogue_t::create_profile  =================================================

std::string rogue_t::create_profile( save_e stype )
{
  std::string profile_str = player_t::create_profile( stype );

  // Break out early if we are not saving everything, or gear
  if ( !(stype & SAVE_PLAYER ) && !(stype & SAVE_GEAR ) )
  {
    return profile_str;
  }

  std::string term = "\n";

  if ( weapon_data[ WEAPON_MAIN_HAND ].secondary_weapon_data.active() ||
       weapon_data[ WEAPON_OFF_HAND ].secondary_weapon_data.active() )
  {
    profile_str += term;
    profile_str += "# Secondary weapons used in conjunction with weapon swapping are defined below.";
    profile_str += term;
  }

  if ( weapon_data[ WEAPON_MAIN_HAND ].secondary_weapon_data.active() )
  {
    profile_str += "main_hand_secondary=";
    profile_str += weapon_data[ WEAPON_MAIN_HAND ].secondary_weapon_data.encoded_item() + term;
    if ( sim -> save_gear_comments &&
         ! weapon_data[ WEAPON_MAIN_HAND ].secondary_weapon_data.encoded_comment().empty() )
    {
      profile_str += "# ";
      profile_str += weapon_data[ WEAPON_MAIN_HAND ].secondary_weapon_data.encoded_comment();
      profile_str += term;
    }
  }

  if ( weapon_data[ WEAPON_OFF_HAND ].secondary_weapon_data.active() )
  {
    profile_str += "off_hand_secondary=";
    profile_str += weapon_data[ WEAPON_OFF_HAND ].secondary_weapon_data.encoded_item() + term;
    if ( sim -> save_gear_comments &&
         ! weapon_data[ WEAPON_OFF_HAND ].secondary_weapon_data.encoded_comment().empty() )
    {
      profile_str += "# ";
      profile_str += weapon_data[ WEAPON_OFF_HAND ].secondary_weapon_data.encoded_comment();
      profile_str += term;
    }
  }

  return profile_str;
}

// rogue_t::init_items ======================================================

void rogue_t::init_items()
{
  player_t::init_items();

  // Initialize weapon swapping data structures for primary weapons here
  weapon_data[ WEAPON_MAIN_HAND ].weapon_data[ WEAPON_PRIMARY ] = main_hand_weapon;
  weapon_data[ WEAPON_MAIN_HAND ].item_data[ WEAPON_PRIMARY ] = &( items[ SLOT_MAIN_HAND ] );
  weapon_data[ WEAPON_OFF_HAND ].weapon_data[ WEAPON_PRIMARY ] = off_hand_weapon;
  weapon_data[ WEAPON_OFF_HAND ].item_data[ WEAPON_PRIMARY ] = &( items[ SLOT_OFF_HAND ] );

  if ( ! weapon_data[ WEAPON_MAIN_HAND ].secondary_weapon_data.options_str.empty() )
  {
    weapon_data[ WEAPON_MAIN_HAND ].secondary_weapon_data.init();
    weapon_data[ WEAPON_MAIN_HAND ].weapon_data[ WEAPON_SECONDARY ] = main_hand_weapon;
    weapon_data[ WEAPON_MAIN_HAND ].item_data[ WEAPON_SECONDARY ] = &( weapon_data[ WEAPON_MAIN_HAND ].secondary_weapon_data );

    // Restore primary main hand weapon after secondary weapon init
    main_hand_weapon = weapon_data[ WEAPON_MAIN_HAND ].weapon_data[ WEAPON_PRIMARY ];
  }

  if ( ! weapon_data[ WEAPON_OFF_HAND ].secondary_weapon_data.options_str.empty() )
  {
    weapon_data[ WEAPON_OFF_HAND ].secondary_weapon_data.init();
    weapon_data[ WEAPON_OFF_HAND ].weapon_data[ WEAPON_SECONDARY ] = off_hand_weapon;
    weapon_data[ WEAPON_OFF_HAND ].item_data[ WEAPON_SECONDARY ] = &( weapon_data[ WEAPON_OFF_HAND ].secondary_weapon_data );

    // Restore primary off hand weapon after secondary weapon init
    main_hand_weapon = weapon_data[ WEAPON_OFF_HAND ].weapon_data[ WEAPON_PRIMARY ];
  }
}

// rogue_t::init_special_effects ============================================

void rogue_t::init_special_effects()
{
  player_t::init_special_effects();
  
  if ( unique_gear::find_special_effect( this, 448000 ) )
  {
    std::vector<unsigned> poison_ids = {
      spell.instant_poison->effectN( 1 ).trigger()->id(),
      spell.crippling_poison->effectN( 1 ).trigger()->id(),
      spell.wound_poison->effectN( 1 ).trigger()->id(),
      talent.rogue.atrophic_poison->effectN( 1 ).trigger()->id(),
      talent.rogue.numbing_poison->effectN( 1 ).trigger()->id(),
      talent.assassination.deadly_poison->effectN( 1 ).trigger()->id(),
      talent.assassination.amplifying_poison->effectN( 3 ).trigger()->id()
    };
    range::erase_remove( poison_ids, 0 );

    callbacks.register_callback_trigger_function(
      448000, dbc_proc_callback_t::trigger_fn_type::CONDITION,
      [ poison_ids ]( const dbc_proc_callback_t*, const proc_data_t& data, player_t*, action_state_t* s, proc_trigger_type_e ) {
        return !s->action->special || range::contains( poison_ids, data->id() );
    } );
  }

  if ( weapon_data[ WEAPON_MAIN_HAND ].item_data[ WEAPON_SECONDARY ] )
  {
    for ( size_t i = 0, end = weapon_data[ WEAPON_MAIN_HAND ].item_data[ WEAPON_SECONDARY ] -> parsed.special_effects.size();
          i < end; ++i )
    {
      special_effect_t* effect = weapon_data[ WEAPON_MAIN_HAND ].item_data[ WEAPON_SECONDARY ] -> parsed.special_effects[ i ];
      unique_gear::initialize_special_effect_2( effect );
    }
  }

  if ( weapon_data[ WEAPON_OFF_HAND ].item_data[ WEAPON_SECONDARY ] )
  {
    for ( size_t i = 0, end = weapon_data[ WEAPON_OFF_HAND ].item_data[ WEAPON_SECONDARY ] -> parsed.special_effects.size();
          i < end; ++i )
    {
      special_effect_t* effect = weapon_data[ WEAPON_OFF_HAND ].item_data[ WEAPON_SECONDARY ] -> parsed.special_effects[ i ];
      unique_gear::initialize_special_effect_2( effect );
    }
  }

  // BracketSim legacy compatibility: Edge of Night (186398). Max Aura Level 60 - the game switches
  // the effect off above 60, and the dagger requires 60, so this is a level 60 item only.
  {
    const spell_data_t* driver = find_spell( 357595 );
    const item_t* dagger = nullptr;
    double damage = 0.0;
    for ( const auto& it : items )
    {
      if ( it.parsed.data.id != 186398 || !driver->ok() )
        continue;
      damage += driver->effectN( 1 ).average( &it );
      if ( !dagger )
        dagger = &it;
    }
    if ( dagger && damage > 0 && ( !driver->max_level() || true_level <= as<int>( driver->max_level() ) ) )
    {
      struct strike_t : public unique_gear::proc_spell_t
      {
        double amount;
        strike_t( rogue_t* p, const item_t* item, double a )
          : proc_spell_t( "banshees_blight", p, p->find_spell( 358126 ), item ), amount( a )
        {
          base_dd_min = base_dd_max = a;
        }
        double base_da_min( const action_state_t* ) const override { return amount; }
        double base_da_max( const action_state_t* ) const override { return amount; }
      };

      legacy_banshees_blight.driver = driver;
      legacy_banshees_blight.damage = damage;
      legacy_banshees_blight.strike = new strike_t( this, dagger, damage );

      auto const blight_driver = new special_effect_t( this );
      blight_driver->name_str = "banshees_blight_driver";
      blight_driver->spell_id = driver->id();
      blight_driver->item = const_cast<item_t*>( dagger );
      blight_driver->proc_flags_ = driver->proc_flags();
      blight_driver->proc_flags2_ = PF2_ALL_HIT;
      special_effects.push_back( blight_driver );

      struct blight_cb_t : public dbc_proc_callback_t
      {
        rogue_t* rogue;
        blight_cb_t( rogue_t* p, const special_effect_t& e ) : dbc_proc_callback_t( p, e ), rogue( p ) {}

        void execute( const spell_data_t*, player_t* t, action_state_t* s ) override
        {
          player_t* target = s && s->target ? s->target : t;
          if ( !target || !target->is_enemy() )
            return;
          auto td = rogue->get_target_data( target );
          const double hp = target->health_percentage();
          const int want = hp < 25 ? 4 : hp < 50 ? 3 : hp < 75 ? 2 : 1;
          const int have = td->debuffs.banshees_blight->check();
          // Upstream: a target that heals never loses a stack.
          if ( have < want )
            td->debuffs.banshees_blight->trigger( want - have );
        }
      };
      auto cb = new blight_cb_t( this, *blight_driver );
      cb->initialize();
    }
  }

  if ( talent.trickster.thousand_cuts->ok() )
  {
    auto const thousand_cuts_driver = new special_effect_t( this );
    thousand_cuts_driver->name_str = "thousand_cuts_driver";
    thousand_cuts_driver->spell_id = talent.trickster.thousand_cuts->id();
    thousand_cuts_driver->proc_flags_ = talent.trickster.thousand_cuts->proc_flags();
    thousand_cuts_driver->proc_flags2_ = PF2_ALL_HIT;
    special_effects.push_back( thousand_cuts_driver );

    struct thousand_cuts_cb_t : public dbc_proc_callback_t
    {
      rogue_t* rogue;

      thousand_cuts_cb_t( rogue_t* p, const special_effect_t& e )
        : dbc_proc_callback_t( p, e ), rogue( p )
      {
      }

      void execute( const spell_data_t* spell, player_t* t, action_state_t* s ) override
      {
        dbc_proc_callback_t::execute( spell, t, s );
        rogue->buffs.unseen_blade_cd->expire();
      }
    };

    auto cb = new thousand_cuts_cb_t( this, *thousand_cuts_driver );
    cb->initialize();
  }

  if ( talent.deathstalker.singular_focus->ok() )
  {
    auto const singular_focus_driver = new special_effect_t( this );
    singular_focus_driver->name_str = "singular_focus_driver";
    singular_focus_driver->spell_id = talent.deathstalker.singular_focus->id();
    singular_focus_driver->proc_flags_ = talent.deathstalker.singular_focus->proc_flags();
    singular_focus_driver->proc_flags2_ = PF2_ALL_HIT | PF2_PERIODIC_DAMAGE;
    special_effects.push_back( singular_focus_driver );

    struct singular_focus_cb_t : public dbc_proc_callback_t
    {
      rogue_t* rogue;
      const double multiplier;

      singular_focus_cb_t( rogue_t* p, const special_effect_t& e )
        : dbc_proc_callback_t( p, e ), rogue( p ), multiplier( p->talent.deathstalker.singular_focus->effectN( 1 ).percent() )
      {
      }

      void execute( const spell_data_t* spell, player_t* t, action_state_t* s ) override
      {
        dbc_proc_callback_t::execute( spell, t, s );

        if ( rogue->sim->active_enemies == 1 )
          return;

        buff_t* debuff = rogue->deathstalkers_mark_debuff;
        if ( !debuff || !debuff->check() || debuff->player == t || debuff->player->is_sleeping() )
          return;

        if ( !rogue->active.deathstalker.singular_focus )
          return;

        rogue->active.deathstalker.singular_focus->trigger_residual_action( s, multiplier, false, false, debuff->player );
      }
    };

    auto cb = new singular_focus_cb_t( this, *singular_focus_driver );
    cb->initialize();
  }

}

// rogue_t::init_finished ===================================================

void rogue_t::init_finished()
{
  weapon_data[ WEAPON_MAIN_HAND ].initialize();
  weapon_data[ WEAPON_OFF_HAND ].initialize();

  player_t::init_finished();

  // BracketSim (12 Oct 2026): Landslide (enchant buff 74245, 1 PPM on its weapon's hits) also rolls on the lethal-poison
  // hits that weapon's hits apply. An Assassination dummy log (WarcraftLogs RYxbPkBLXqAV6Ndp, Landslide main hand):
  // weapon hits that also landed a Deadly Poison procced it ~1.5x as often as clean hits - a poison from the other hand
  // is no extra roll - and its 23 procs are 1.08 PPM over main-hand hits plus main-hand poisons. Other classes unchanged.
  const std::pair<const weapon_t*, const char*> hands[] = { { &main_hand_weapon, "landslide" },
                                                            { &off_hand_weapon, "landslide_oh" } };
  for ( const auto& [ w, name ] : hands )
  {
    buff_t* landslide = buff_t::find( this, name );
    if ( !landslide || w->type == WEAPON_NONE || w->swing_time <= timespan_t::zero() )
      continue;
    const double chance = w->swing_time.total_seconds() / 60.0;  // old-style 1 PPM: weapon speed / 60 a roll
    bracketsim.poison_hit_listeners.push_back( [ this, landslide, w, chance ]( player_t*, const weapon_t* hand ) {
      if ( hand == w && rng().roll( chance ) )
        landslide->trigger();
    } );
  }
}

// rogue_t::reset ===========================================================


// BracketSim legacy compatibility: Vision of Perfection (Heart of Azeroth major
// essence). The engine procs it and calls this; each spec fires its signature
// cooldown early, at the fraction of its duration the essence grants.
void rogue_t::vision_of_perfection_proc()
{
  auto essence = find_azerite_essence( "Vision of Perfection" );
  if ( !essence.enabled() )
    return;

  double mult = essence.spell( 1u )->effectN( 1 ).percent() +
                essence.spell( 2u, essence_spell::UPGRADE )->effectN( 1 ).percent();

  // BracketSim legacy (12 Nov 2026, the author: "it should use what it genuinely says"): Assassination marks the target
  // with Vendetta (297738) for the essence's share of its 20 sec.
  buff_t* window = nullptr;
  switch ( specialization() )
  {
    case ROGUE_ASSASSINATION:
      window = get_target_data( target )->debuffs.legacy_vendetta;
      break;
    case ROGUE_OUTLAW:
      window = buffs.adrenaline_rush;
      break;
    case ROGUE_SUBTLETY:
      window = buffs.shadow_blades;
      break;
    default:
      break;
  }

  if ( !window || mult <= 0 )
    return;

  timespan_t dur = window->buff_duration() * mult;
  if ( window->check() )
    window->extend_duration( dur );
  else
    window->trigger( 1, buff_t::DEFAULT_VALUE(), -1.0, dur );
}

void rogue_t::reset()
{
  player_t::reset();

  waiting_for_stance_delay_ready_event = false;

  venomous_wounds_accumulator = 0;

  if( options.initial_shadow_techniques >= 0 )
    shadow_techniques_counter = options.initial_shadow_techniques;
  else
    shadow_techniques_counter = rng().range( 0, 4 );

  danse_macabre_tracker.clear();
  deathstalkers_mark_debuff = nullptr;
  legacy_last_rupture_target = nullptr;

  // BracketSim legacy compatibility: these runeforge counters are combat state
  // and must not carry over into the next iteration.
  legendary.guile_charm_counter = 0;
  legendary.duskwalkers_patch_counter = 0.0;

  restealth_allowed = false;

  weapon_data[ WEAPON_MAIN_HAND ].reset();
  weapon_data[ WEAPON_OFF_HAND ].reset();
}

// rogue_t::activate ========================================================

struct restealth_callback_t
{
  rogue_t* r;
  restealth_callback_t( rogue_t* p ) : r( p )
  { }

  void operator()( player_t* )
  {
    // Special case: We allow stealth when the actor has no active targets
    // (which excludes invulnerable ones if ignore_invulnerable_targets is set like in the DungeonSlice fightstyle).
    // This allows us to better approximate restealthing in dungeons.
    if ( r->sim->target_non_sleeping_list.empty() )
    {
      r->restealth_allowed = true;
      r->cancel_auto_attacks();
    }
  }
};

void rogue_t::activate()
{
  player_t::activate();

  sim->target_non_sleeping_list.register_callback( restealth_callback_t( this ) );

  if ( talent.subtlety.the_first_dance->ok() )
  {
    // Technically speaking this is a 6s timer but % chance makes more sense for composite dungeon sims
    register_on_combat_state_callback( [ this ]( player_t*, bool c ) {
      if ( !c && rng().roll( options.the_first_dance_trigger_rate ) )
      {
        buffs.the_first_dance->trigger();
      }
    } );
  }
}

// rogue_t::break_stealth ===================================================

void rogue_t::break_stealth()
{
  restealth_allowed = false;

  // Trigger Subterfuge
  if ( talent.rogue.subterfuge->ok() && !buffs.subterfuge->check() && stealthed( STEALTH_BASIC ) )
  {
    timespan_t buff_duration = ( specialization() == ROGUE_SUBTLETY ? talent.rogue.subterfuge->effectN( 4 ).time_value() :
                                                                      talent.rogue.subterfuge->effectN( 2 ).time_value() );
    buffs.subterfuge->trigger( buff_duration );
  }

  // Expiry delayed by 1ms in order to have it processed on the next tick. This seems to be what the server does.
  if ( player_t::buffs.shadowmeld->check() )
  {
    player_t::buffs.shadowmeld->expire( 1_ms );
  }

  if ( buffs.stealth->check() )
  {
    buffs.stealth->expire( 1_ms );
  }

  if ( buffs.vanish->check() )
  {
    buffs.vanish->expire( 1_ms );
  }
}

// rogue_t::cancel_auto_attack ==============================================

void rogue_t::cancel_auto_attacks()
{
  // Cancel scheduled AA events and record the swing timer to reference on restart
  if ( melee_main_hand && melee_main_hand->execute_event )
  {
    melee_main_hand->canceled = true;
    melee_main_hand->prev_scheduled_time = melee_main_hand->execute_event->occurs();
  }

  if ( melee_off_hand && melee_off_hand->execute_event )
  {
    melee_off_hand->canceled = true;
    melee_off_hand->prev_scheduled_time = melee_off_hand->execute_event->occurs();
  }

  player_t::cancel_auto_attacks();
}

// rogue_t::swap_weapon =====================================================

void rogue_t::swap_weapon( weapon_slot_e slot, current_weapon_e to_weapon, bool in_combat )
{
  if ( weapon_data[ slot ].current_weapon == to_weapon )
  {
    return;
  }

  if ( ! weapon_data[ slot ].item_data[ to_weapon ] )
  {
    return;
  }

  sim->print_debug( "{} performing weapon swap from {} to {}", *this,
                    *weapon_data[ slot ].item_data[ !to_weapon ], *weapon_data[ slot ].item_data[ to_weapon ] );

  // First, swap stats on actor, but only if it is in combat. Outside of combat (basically
  // during iteration reset) there is no need to adjust actor stats, as they are always reset to
  // the primary weapons.
  for ( stat_e i = STAT_NONE; in_combat && i < STAT_MAX; i++ )
  {
    stat_loss( i, weapon_data[ slot ].stats_data[ ! to_weapon ].get_stat( i ) );
    stat_gain( i, weapon_data[ slot ].stats_data[ to_weapon ].get_stat( i ) );
  }

  weapon_t* target_weapon = &( slot == WEAPON_MAIN_HAND ? main_hand_weapon : off_hand_weapon );
  action_t* target_action = slot == WEAPON_MAIN_HAND ? main_hand_attack : off_hand_attack;

  // Swap the actor weapon object
  *target_weapon = weapon_data[ slot ].weapon_data[ to_weapon ];
  target_action -> base_execute_time = target_weapon -> swing_time;

  // Enable new weapon callback(s)
  weapon_data[ slot ].callback_state( to_weapon, true );

  // Disable old weapon callback(s)
  weapon_data[ slot ].callback_state( static_cast<current_weapon_e>( ! to_weapon ), false );

  // Reset swing timer of the weapon
  if ( target_action -> execute_event )
  {
    event_t::cancel( target_action -> execute_event );
    target_action -> schedule_execute();
  }

  // Track uptime
  if ( to_weapon == WEAPON_PRIMARY )
  {
    weapon_data[ slot ].secondary_weapon_uptime -> expire();
  }
  else
  {
    weapon_data[ slot ].secondary_weapon_uptime -> trigger();
  }

  // Set the current weapon wielding state for the slot
  weapon_data[ slot ].current_weapon = to_weapon;
}

// rogue_t::stealthed =======================================================

bool rogue_t::stealthed( uint32_t stealth_mask, bool check_lag ) const
{
  if ( ( stealth_mask & STEALTH_NORMAL ) && buffs.stealth->check() )
    return true;

  if ( ( stealth_mask & STEALTH_VANISH ) && buffs.vanish->check() )
    return true;

  if ( ( stealth_mask & STEALTH_SHADOW_DANCE ) && buffs.shadow_dance->check() &&
       ( !check_lag || !waiting_for_stance_delay_ready_event ) )
    return true;

  if ( ( stealth_mask & STEALTH_SUBTERFUGE ) && buffs.subterfuge->check() )
    return true;

  if ( ( stealth_mask & STEALTH_SHADOWMELD ) && player_t::buffs.shadowmeld->check() )
    return true;

  if ( ( stealth_mask & STEALTH_IMPROVED_GARROTE ) && talent.assassination.improved_garrote->ok() &&
       ( buffs.improved_garrote->check() || buffs.improved_garrote_aura->check() ) )
    return true;

  return false;
}

// rogue_t::arise ===========================================================

void rogue_t::arise()
{
  player_t::arise();

  if ( talent.rogue.supercharger->ok() && options.initial_supercharged_cp > 0 )
  {
    for ( size_t i = 0; i < as<size_t>( options.initial_supercharged_cp ); i++ )
    {
      buffs.supercharger[ i ]->trigger();
    }
  }

  if ( talent.subtlety.the_first_dance->ok() )
  {
    buffs.the_first_dance->trigger(); // Does not currently reset the timer on pull
  }
}

// rogue_t::combat_begin ====================================================

void rogue_t::combat_begin()
{
  player_t::combat_begin();
}

// rogue_t::energy_regen_per_second =========================================

double rogue_t::resource_regen_per_second( resource_e r ) const
{
  double reg = player_t::resource_regen_per_second( r );

  // We handle some energy gain increases in rogue_t::regen() instead of the resource_regen_per_second method in order to better track their benefits.
  // For simple implementation without separate tracking, can put stuff here.

  return reg;
}

// rogue_t::non_stacking_movement_modifier ==================================

double rogue_t::non_stacking_movement_modifier() const
{
  double ms = player_t::non_stacking_movement_modifier();

  if ( buffs.sprint->up() )
    ms = std::max( buffs.sprint->check_value(), ms );

  if ( buffs.shadowstep->up() )
    ms = std::max( buffs.shadowstep->check_value(), ms );

  return ms;
}

// rogue_t::stacking_movement_modifier===================================

double rogue_t::stacking_movement_modifier() const
{
  double ms = player_t::stacking_movement_modifier();

  ms += talent.rogue.fleet_footed->effectN( 1 ).percent();
  ms += spell.fleet_footed->effectN( 1 ).percent(); // DFALPHA: Duplicate passive?
  ms += talent.outlaw.hit_and_run->effectN( 1 ).percent();
  ms += buffs.acrobatic_strikes->check_stack_value();

  if ( stealthed( ( STEALTH_BASIC | STEALTH_ROGUE ) ) )
  {
    ms += talent.rogue.shadowrunner->effectN( 1 ).percent();
  }

  return ms;
}

// rogue_t::regen ===========================================================

void rogue_t::regen( timespan_t periodicity )
{
  player_t::regen( periodicity );

  // We handle some energy gain increases here instead of the resource_regen_per_second method in order to better track their benefits.
  // IMPORTANT NOTE: If anything is updated/added here, rogue_t::create_resource_expression() needs to be updated as well to reflect this
  if ( !resources.is_infinite( RESOURCE_ENERGY ) )
  {
    // Multiplicative energy gains
    double mult_regen_base = periodicity.total_seconds() * resource_regen_per_second( RESOURCE_ENERGY );

    if ( buffs.adrenaline_rush->up() )
    {
      double energy_regen = mult_regen_base * buffs.adrenaline_rush->data().effectN( 1 ).percent();
      resource_gain( RESOURCE_ENERGY, energy_regen, gains.adrenaline_rush );
      mult_regen_base += energy_regen;
    }

    if ( talent.assassination.dashing_scoundrel->ok() )
    {
      double energy_regen = mult_regen_base * talent.assassination.dashing_scoundrel->effectN( 2 ).percent() *
        ( active.lethal_poison_dtb ? 2 : active.lethal_poison ? 1 : 0 );

      resource_gain( RESOURCE_ENERGY, energy_regen, gains.dashing_scoundrel );
    }
  }
}

// rogue_t::available =======================================================

timespan_t rogue_t::available() const
{
  if ( ready_type == READY_POLL )
    return player_t::available();

  const double energy = resources.current[ RESOURCE_ENERGY ];
  if ( energy >= rogue_ready_trigger_threshold )
    return 100_ms;

  // TODO -- See if this is improved by considering more regen sources
  return std::max( 100_ms, timespan_t::from_seconds( ( rogue_ready_trigger_threshold - energy ) /
                                                     resource_regen_per_second( RESOURCE_ENERGY ) ) );
}

// rogue_t::convert_hybrid_stat ==============================================

stat_e rogue_t::convert_hybrid_stat( stat_e s ) const
{
  // this converts hybrid stats that either morph based on spec or only work
  // for certain specs into the appropriate "basic" stats
  switch ( s )
  {
    case STAT_STR_AGI_INT:
    case STAT_AGI_INT:
    case STAT_STR_AGI:
      return STAT_AGILITY;
      // This is a guess at how STR/INT gear will work for Rogues, TODO: confirm
      // This should probably never come up since rogues can't equip plate, but....
    case STAT_STR_INT:
      return STAT_NONE;
    case STAT_SPIRIT:
      return STAT_NONE;
    case STAT_BONUS_ARMOR:
      return STAT_NONE;
    default: return s;
  }
}

// ROGUE MODULE INTERFACE ===================================================

class rogue_module_t : public module_t
{
public:
  rogue_module_t() : module_t( ROGUE ) {}

  player_t* create_player( sim_t* sim, util::string_view name, race_e r = RACE_NONE ) const override
  {
    return new rogue_t( sim, name, r );
  }

  bool valid() const override
  { return true; }

  void register_hotfixes() const override
  {
    hotfix::register_effect( "Rogue", "2026-08-04", "Venomous Wounds generates more Energy when multiple targets are affected by your bleeds", 1250174,
                             hotfix::HOTFIX_FLAG_PTR )
      .field( "base_value" )
      .operation( hotfix::HOTFIX_SET )
      .modifier( 55 )
      .verification_value( 78 );
  }

  void register_actor_initializers( sim_t* ) const override {}
};

} // UNNAMED NAMESPACE

const module_t* module_t::rogue()
{
  static rogue_module_t m;
  return &m;
}
