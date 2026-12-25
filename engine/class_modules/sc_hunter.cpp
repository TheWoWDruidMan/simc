//==========================================================================
// Dedmonwakeen's DPS-DPM Simulator.
// Send questions to natehieter@gmail.com
// ==========================================================================

#include <memory>
#include <optional>

#include "simulationcraft.hpp"

// BracketSim legacy compatibility: Shadowlands conduits.
#include "player/legacy_conduits.hpp"
#include "player/pet_spawner.hpp"
#include "class_modules/apl/apl_hunter.hpp"

namespace
{ // UNNAMED NAMESPACE

// helper smartpointer-like struct for spell data pointers
struct spell_data_ptr_t
{
  spell_data_ptr_t():
    data_( spell_data_t::not_found() ) {}

  spell_data_ptr_t( const spell_data_t* s ):
    data_( s ? s : spell_data_t::not_found() ) {}

  spell_data_ptr_t& operator=( const spell_data_t* s )
  {
    data_ = s ? s : spell_data_t::not_found();
    return *this;
  }

  const spell_data_t* operator->() const { return data_; }

  operator const spell_data_t*() const { return data_; }

  bool ok() const { return data_ -> ok(); }

  const spell_data_t* data_;
};

static void print_affected_by( const action_t* a, const spelleffect_data_t& effect, util::string_view label = {} )
{
  fmt::memory_buffer out;
  const spell_data_t& spell = *effect.spell();
  const auto& spell_text = a->player->dbc->spell_text( spell.id() );

  fmt::format_to( std::back_inserter(out), "{} {} is affected by {}", *a->player, *a, spell.name_cstr() );
  if ( spell_text.rank() )
    fmt::format_to( std::back_inserter(out), " (desc={})", spell_text.rank() );
  fmt::format_to( std::back_inserter(out), " (id={}) effect#{}", spell.id(), effect.spell_effect_num() + 1 );
  if ( !label.empty() )
    fmt::format_to( std::back_inserter(out), ": {}", label );

  a -> sim -> print_debug( "{}", util::string_view( out.data(), out.size() ) );
}

static bool check_affected_by( action_t* a, const spelleffect_data_t& effect )
{
  bool affected = a->data().affected_by( effect ) || a->data().affected_by_label( effect );
  if ( affected && a->sim->debug )
    print_affected_by( a, effect );
  return affected;
}

struct damage_affected_by {
  uint8_t direct = 0;
  uint8_t tick = 0;
};

static damage_affected_by parse_damage_affecting_aura( action_t* a, spell_data_ptr_t spell )
{
  damage_affected_by affected_by;
  for ( const spelleffect_data_t& effect : spell -> effects() )
  {
    if ( effect.type() != E_APPLY_AURA )
      continue;

    if ( effect.base_value() == 0.0 && effect.sp_coeff() == 0.0 && a->data().affected_by( effect ) )
    {
      a->sim->print_debug( "Filtered out {} (id={}) effect#{} from affecting {} {} because it has a base value and sp_coeff of 0.0. This usually means it is conditionally affected by a talent, tier or other effect not present in this simulation", effect.spell()->name_cstr(), effect.spell()->id(), effect.spell_effect_num() + 1, *a->player, *a );
      continue;
    }

    if ( ( effect.subtype() == A_MOD_DAMAGE_FROM_CASTER_SPELLS && a->data().affected_by( effect ) ) ||
         ( effect.subtype() == A_MOD_DAMAGE_FROM_CASTER_SPELLS_LABEL && a->data().affected_by_label( effect ) ) )
    {
      affected_by.direct = as<uint8_t>( effect.spell_effect_num() + 1 );
      affected_by.tick   = as<uint8_t>( effect.spell_effect_num() + 1 );
      print_affected_by( a, effect, "spell damage taken increase" );

      return affected_by;
    }

    if ( ( effect.subtype() == A_ADD_PCT_MODIFIER && a->data().affected_by( effect ) ) ||
         ( effect.subtype() == A_ADD_PCT_LABEL_MODIFIER && a->data().affected_by_label( effect ) ) )
    {
      if ( effect.misc_value1() == P_GENERIC )
      {
        affected_by.direct = as<uint8_t>( effect.spell_effect_num() + 1 );
        print_affected_by( a, effect, "direct damage increase" );
      }
      else if ( effect.misc_value1() == P_TICK_DAMAGE )
      {
        affected_by.tick = as<uint8_t>( effect.spell_effect_num() + 1 );
        print_affected_by( a, effect, "tick damage increase" );
      }
    }
  }
  return affected_by;
}

namespace cdwaste {

struct action_data_t
{
  simple_sample_data_with_min_max_t exec;
  simple_sample_data_with_min_max_t cumulative;
  timespan_t iter_sum;

  void update_ready( const action_t* action, timespan_t cd )
  {
    const cooldown_t* cooldown = action -> cooldown;
    sim_t* sim = action -> sim;
    if ( ( cd > 0_ms || ( cd <= 0_ms && cooldown -> duration > 0_ms ) ) &&
         cooldown -> current_charge == cooldown -> charges && cooldown -> last_charged > 0_ms &&
         cooldown -> last_charged < sim -> current_time() )
    {
      timespan_t time_ = sim -> current_time() - cooldown -> last_charged;
      if ( sim -> debug )
      {
        sim -> out_debug.print( "{} {} cooldown waste tracking waste={} exec_time={}",
                                action -> player -> name(), action -> name(),
                                time_, action -> time_to_execute );
      }
      time_ -= action -> time_to_execute;

      if ( time_ > 0_ms )
      {
        exec.add( time_.total_seconds() );
        iter_sum += time_;
      }
    }
  }
};

struct player_data_t
{
  using record_t = std::pair<std::string, std::unique_ptr<action_data_t>>;
  std::vector<record_t> data_;

  action_data_t* get( const action_t* a )
  {
    auto it = range::find( data_, a -> name_str, &record_t::first );
    if ( it != data_.cend() )
      return it -> second.get();

    data_.emplace_back( a -> name_str, std::make_unique<action_data_t>( ) );
    return data_.back().second.get();
  }

  void merge( const player_data_t& other )
  {
    for ( size_t i = 0, end = data_.size(); i < end; i++ )
    {
      data_[ i ].second -> exec.merge( other.data_[ i ].second -> exec );
      data_[ i ].second -> cumulative.merge( other.data_[ i ].second -> cumulative );
    }
  }

  void datacollection_begin()
  {
    for ( auto& rec : data_ )
      rec.second -> iter_sum = 0_ms;
  }

  void datacollection_end()
  {
    for ( auto& rec : data_ )
      rec.second -> cumulative.add( rec.second -> iter_sum.total_seconds() );
  }
};

void print_html_report( const player_t& player, const player_data_t& data, report::sc_html_stream& os )
{
  if ( data.data_.empty() )
    return;

  os << "<h3 class='toggle open'>Cooldown waste details</h3>\n"
     << "<div class='toggle-content'>\n";

  os << "<table class='sc' style='float: left;margin-right: 10px;'>\n"
     << "<tr>"
     << "<th></th>"
     << "<th colspan='3'>Seconds per Execute</th>"
     << "<th colspan='3'>Seconds per Iteration</th>"
     << "</tr>\n"
     << "<tr>"
     << "<th>Ability</th>"
     << "<th>Average</th><th>Minimum</th><th>Maximum</th>"
     << "<th>Average</th><th>Minimum</th><th>Maximum</th>"
     << "</tr>\n";

  size_t n = 0;
  for ( const auto& rec : data.data_ )
  {
    const auto& entry = rec.second -> exec;
    if ( entry.count() == 0 )
      continue;

    const auto& iter_entry = rec.second -> cumulative;
    const action_t* a = player.find_action( rec.first );

    ++n;
    fmt::print( os,
      "<tr{}>"
      "<td class='left'>{}</td>"
      "<td class='right'>{:.3f}</td><td class='right'>{:.3f}</td><td class='right'>{:.3f}</td>"
      "<td class='right'>{:.3f}</td><td class='right'>{:.3f}</td><td class='right'>{:.3f}</td>"
      "</tr>\n",
      n & 1 ? " class='odd'" : "",
      a ? report_decorators::decorated_action( *a ) : util::encode_html( rec.first ),
      entry.mean(), entry.min(), entry.max(),
      iter_entry.mean(), iter_entry.min(), iter_entry.max()
    );
  }

  os << "</table>\n"
     << "</div>\n"
     << "<div class='clear'></div>\n";
}

} // end namespace cd_waste

// ==========================================================================
// Hunter
// ==========================================================================

enum howl_of_the_pack_leader_beast
{
  WYVERN,
  BOAR,
  BEAR
};

struct maybe_bool {

  enum class value_e : uint8_t {
    None, True, False
  };

  constexpr maybe_bool() = default;

  constexpr maybe_bool& operator=( bool val ) {
    set( val );
    return *this;
  }

  constexpr void set( bool val ) {
    value_ = val ? value_e::True : value_e::False;
  }

  constexpr bool is_none() const { return value_ == value_e::None; }

  constexpr operator bool() const { return value_ == value_e::True; }

  value_e value_ = value_e::None;
};

template <typename Data, typename Base = action_state_t>
struct hunter_action_state_t : public Base, public Data
{
  static_assert( std::is_base_of_v<action_state_t, Base> );
  static_assert( std::is_default_constructible_v<Data> ); // required for initialize
  static_assert( std::is_copy_assignable_v<Data> ); // required for copy_state

  using Base::Base;

  void initialize() override
  {
    Base::initialize();
    *static_cast<Data*>( this ) = Data{};
  }

  std::ostringstream& debug_str( std::ostringstream& s ) override
  {
    Base::debug_str( s );
    if constexpr ( fmt::is_formattable<Data>::value )
      fmt::print( s, " {}", *static_cast<const Data*>( this ) );
    return s;
  }

  void copy_state( const action_state_t* o ) override
  {
    Base::copy_state( o );
    *static_cast<Data*>( this ) = *static_cast<const Data*>( debug_cast<const hunter_action_state_t*>( o ) );
  }
};

struct pet_amount_expr_t : public expr_t
{
public:
  action_t& action;
  action_t& pet_action;
  action_state_t* state;

  pet_amount_expr_t( util::string_view name, action_t& a, action_t& pet_a )
    : expr_t( name ), action( a ), pet_action( pet_a ), state( pet_a.get_state() )
  {
    state->n_targets = 1;
    state->chain_target = 0;
    state->result = RESULT_HIT;
  }

  double evaluate() override
  {
    state->target = action.target;
    pet_action.snapshot_state( state, result_amount_type::DMG_DIRECT );

    state->result_amount = pet_action.calculate_direct_amount( state );
    state->target->target_mitigation( action.get_school(), result_amount_type::DMG_DIRECT, state );

    return state->result_amount;
  }

  ~pet_amount_expr_t() override
  {
    delete state;
  }
};

struct hunter_t;

namespace pets
{
struct natures_ally_pet_t;
struct dire_critter_t;
struct dire_beast_t;
struct dark_hound_t;
struct dark_minion_t;
struct fenryr_t;
struct hati_t;
struct bear_t;
struct stable_pet_t;
struct hunter_main_pet_base_t;
struct animal_companion_t;
struct hunter_main_pet_t;
}

namespace events
{
struct tar_trap_aoe_t;
}

struct hunter_td_t: public actor_target_data_t
{
  bool damaged = false;
  // Faking what seems to be GUID based behavior that chooses the Aspect of the Hydra target, which sticks
  // to one particular target in a group unless a higher priority target is introduced or the target dies.
  // Active targets will get a random priority set and be ranked by it when the secondary target is chosen.
  int hydra_priority;

  struct debuffs_t
  {
    buff_t* outland_venom;

    buff_t* spotters_mark;
    buff_t* spotters_mark_rapid_fire;
    buff_t* sentinels_mark;
    buff_t* blood_fletching;

    // Legacy Azerite (Battle for Azeroth)
    buff_t* legacy_steady_aim;
    buff_t* legacy_death_chakram = nullptr;  // 325037: +10% damage taken from the hunter/pet/guardians, 10 s
  } debuffs;

  struct dots_t
  {
    dot_t* explosive_shot;

    dot_t* barbed_shot;
    dot_t* laceration;

    dot_t* wildfire_bomb;
    dot_t* twilight_rot;

    dot_t* sanctified_armaments;

    dot_t* black_arrow;
  } dots;

  hunter_td_t( player_t* target, hunter_t* p );

  void target_demise();
};

struct hunter_t final : public player_t
{
public:

  struct pets_t
  {
    pets::hunter_main_pet_t* main = nullptr;
    pets::animal_companion_t* animal_companion = nullptr;
    spawner::pet_spawner_t<pets::natures_ally_pet_t, hunter_t> natures_ally_pet;
    spawner::pet_spawner_t<pets::dire_beast_t, hunter_t> dire_beast;
    spawner::pet_spawner_t<pets::dark_hound_t, hunter_t> dark_hound;
    spawner::pet_spawner_t<pets::dark_minion_t, hunter_t> dark_minion;
    spawner::pet_spawner_t<pets::fenryr_t, hunter_t> fenryr;
    spawner::pet_spawner_t<pets::hati_t, hunter_t> hati;
    spawner::pet_spawner_t<pets::bear_t, hunter_t> bear;

    pets_t( hunter_t* p ) : 
      natures_ally_pet( "natures_ally_pet", p ),
      dire_beast( "dire_beast", p ),
      dark_hound( "dark_hound", p ),
      dark_minion( "dark_minion", p ),
      fenryr( "fenryr", p ),
      hati( "hati", p ),
      bear( "bear", p )
    {
    }
  } pets;

  struct proc_data_entries_t
  {
    proc_data_t lethal_barbs_energize;
  } proc_data_entries;

  struct tier_sets_t
  {
    // Midnight Season 1 - Whatever the raid is called
    spell_data_ptr_t mid_s1_bm_2pc;
    spell_data_ptr_t mid_s1_bm_4pc;

    spell_data_ptr_t mid_s1_mm_2pc;
    spell_data_ptr_t mid_s1_mm_4pc;
    spell_data_ptr_t mid_s1_mm_4pc_damage;

    spell_data_ptr_t mid_s1_sv_2pc;
    spell_data_ptr_t mid_s1_sv_4pc;

    // Midnight Season 2 - Curse of Ula’tek
    spell_data_ptr_t mid_s2_bm_2pc;
    spell_data_ptr_t mid_s2_bm_4pc;
    spell_data_ptr_t mid_s2_bm_4pc_buff;
    spell_data_ptr_t mid_s2_bm_4pc_damage;

    spell_data_ptr_t mid_s2_mm_2pc;
    spell_data_ptr_t mid_s2_mm_4pc;

    spell_data_ptr_t mid_s2_sv_2pc;
    spell_data_ptr_t mid_s2_sv_4pc;

    // Midnight Season 3
    spell_data_ptr_t mid_s3_bm_2pc;
    spell_data_ptr_t mid_s3_bm_4pc;
    spell_data_ptr_t mid_s3_bm_void_claws;
    spell_data_ptr_t mid_s3_bm_void_nova;

    spell_data_ptr_t mid_s3_mm_2pc;
    spell_data_ptr_t mid_s3_mm_4pc;
    spell_data_ptr_t mid_s3_mm_void_shot;
    spell_data_ptr_t mid_s3_mm_shadow_hunter;

    spell_data_ptr_t mid_s3_sv_2pc;
    spell_data_ptr_t mid_s3_sv_4pc;
    spell_data_ptr_t mid_s3_sv_twilight_rot;
    spell_data_ptr_t mid_s3_sv_twilight_nova;
  } tier_set;

  struct buffs_t
  {
    // Hunter Tree
    buff_t* deathblow;

    // Marksmanship Tree
    buff_t* death_bringer;
    buff_t* precise_shots;
    buff_t* trick_shots;
    buff_t* lock_and_load;
    buff_t* shadow_hunter;
    buff_t* trueshot;

    // BracketSim legacy compatibility: Shadowlands runeforge legendaries that
    // ride a covenant ability.
    buff_t* legacy_pact_of_the_soulstalkers;
    buff_t* legacy_strength_of_the_pack = nullptr;  // conduit 224
    buff_t* legacy_flayers_mark;
    // BracketSim legacy compatibility: Empowered Release (139) and Flame
    // Infusion (252).
    buff_t* legacy_empowered_release;
    buff_t* legacy_flame_infusion;

    // Legacy Azerite (Battle for Azeroth)
    buff_t* legacy_unerring_vision_driver;
    buff_t* legacy_unerring_vision;
    buff_t* unstable_trigger;
    buff_t* bullseye;
    buff_t* bulletstorm;
    buff_t* volley;
    buff_t* focus_fire;

    // Beast Mastery Tree
    buff_t* barbed_shot;
    buff_t* bestial_wrath;
    buff_t* beast_cleave; 
    buff_t* huntmasters_call;
    buff_t* summon_fenryr;
    buff_t* summon_hati;
    buff_t* natures_ally_3;
    buff_t* bloody_frenzy;
    buff_t* void_claws;

    // Survival Tree
    buff_t* tip_of_the_spear;
    buff_t* tip_of_the_spear_boomstick;
    buff_t* tip_of_the_spear_chakram;
    buff_t* mongoose_fury;
    buff_t* bloodseeker;
    buff_t* aspect_of_the_eagle;
    buff_t* wallop;
    buff_t* takedown;
    buff_t* grenade_juggler;
    buff_t* wildfire_imbuement;
    buff_t* raptor_swipe;
    buff_t* shrapnel_bomb;

    // Pet family buffs
    buff_t* endurance_training;
    buff_t* pathfinding;
    buff_t* predators_thirst;

    // Tier Set Bonuses
    buff_t* cobra_fang;

    // Hero Talents 

    // Pack Leader
    buff_t* howl_of_the_pack_leader_wyvern;
    buff_t* howl_of_the_pack_leader_boar;
    buff_t* howl_of_the_pack_leader_bear;
    buff_t* howl_of_the_pack_leader_cooldown;
    buff_t* wyverns_cry;
    buff_t* hogstrider;
    buff_t* stampede;
    buff_t* stampede_incoming;

    // Sentinel
    buff_t* stargazer;
    buff_t* moonlight_chakram;

    // Dark Ranger
    buff_t* withering_fire;
    buff_t* wailing_arrow;

    // BracketSim legacy compatibility: Battle for Azeroth Azerite traits.
    buff_t* blur_of_talons;
    buff_t* dance_of_death;
    buff_t* haze_of_rage;
    buff_t* in_the_rhythm;
    buff_t* legacy_aspect_of_the_wild;
    buff_t* legacy_coordinated_assault;  // BracketSim legacy: Coordinated Assault (360952), for Vision of Perfection
    // BracketSim legacy compatibility: Brutal Projectiles. Auto Shot arms the
    // first; Rapid Fire spends it and stacks the second, which multiplies every
    // tick of the channel.
    buff_t* legacy_brutal_projectiles;
    buff_t* legacy_brutal_projectiles_hidden;
    buff_t* primal_instincts;
    buff_t* primeval_intuition;
    // BracketSim legacy compatibility: Shadowlands runeforge legendaries.
    buff_t* legacy_eagletalons_true_focus;
    buff_t* legacy_flamewakers_cobra_sting;
    buff_t* legacy_nesingwarys_apparatus;
    buff_t* legacy_secrets_of_the_unblinking_vigil;
    // BracketSim legacy: Wild Spirits (Night Fae) - its 15 s aura; value = Wild Mark's damage-taken bonus.
    buff_t* legacy_wild_spirits = nullptr;
    // BracketSim legacy: Resonating Arrow (Kyrian) - 308498, +30% crit chance for the hunter and its pets, 10 s.
    buff_t* legacy_resonating_arrow = nullptr;
  } buffs;

  // BracketSim legacy compatibility: Battle for Azeroth Azerite traits. These
  // powers are still in the live DBC but upstream dropped their class hooks
  // after Battle for Azeroth, so they are restored here. Named legacy_azerite
  // because player_t already owns an "azerite" member.
  struct legacy_azerite_t
  {
    azerite_power_t blur_of_talons;
    azerite_power_t dance_of_death;
    azerite_power_t dire_consequences;
    azerite_power_t feeding_frenzy;
    azerite_power_t focused_fire;
    azerite_power_t haze_of_rage;
    azerite_power_t in_the_rhythm;
    azerite_power_t latent_poison;
    azerite_power_t primal_instincts;
    azerite_power_t primeval_intuition;
    azerite_power_t rapid_reload;
    azerite_power_t serrated_jaws;
    azerite_power_t steady_aim;
    azerite_power_t surging_shots;
    azerite_power_t unerring_vision;
    azerite_power_t venomous_fangs;
    azerite_power_t wilderness_survival;
    azerite_power_t wildfire_cluster;
  } legacy_azerite;

  // BracketSim legacy compatibility: Shadowlands Runecarving powers. Midnight
  // has no runeforge DBC, so each one is switched on by the bonus id its
  // original legendary item carried and is inert on any other character. Three
  // of these share a name with a current talent, so those carry a legacy_
  // prefix and both sources can be active at once.
  // BracketSim legacy compatibility: Shadowlands covenant abilities. Midnight
  // has no covenant DBC, but every covenant spell still resolves, so they are
  // looked up by id and gated on the chosen covenant.
  // BracketSim legacy compatibility: Shadowlands conduits, as id:rank pairs.
  legacy_conduit::set_t legacy_conduits;

  struct legacy_covenant_t
  {
    std::string chosen = "none";
    const spell_data_t* resonating_arrow = spell_data_t::not_found();
    const spell_data_t* flayed_shot = spell_data_t::not_found();
    const spell_data_t* death_chakram = spell_data_t::not_found();
    const spell_data_t* wild_spirits = spell_data_t::not_found();
  } legacy_covenant;

  // BracketSim legacy compatibility: Rae'shalare, Death's Whisper (186414) teaches the Shadowlands
  // Wailing Arrow (355589) - a plain one-minute cooldown, not the Dark Ranger's buff-gated one.
  bool legacy_raeshalare = false;
  // Not pressed by default: measured 26 Sep at 60 with the bow (ilvl 73), 3,000-4,000 iterations,
  // pressing it on cooldown LOST damage at 1, 3 and 5 targets - Marksmanship -0.6/-0.9/-0.9%, Beast
  // Mastery -0.9/-0.8/-0.6%, Survival +0.0% - because its 2 s cast is worth half an Aimed Shot.
  // A player leaves it alone, so the rotation does; hunter.legacy_raeshalare_press=1 or an explicit
  // wailing_arrow line still casts it.
  bool legacy_raeshalare_press = false;

  struct shadowlands_legacy_t
  {
    bool legacy_shadowlands_enabled = true;
    bool call_of_the_wild = false;
    bool dire_command = false;
    bool eagletalons_true_focus = false;
    bool flamewakers_cobra_sting = false;
    bool nesingwarys_apparatus = false;
    bool qapla_eredun_war_order = false;
    bool serpentstalkers_trickery = false;
    bool rylakstalkers_confounding_strikes = false;
    bool rylakstalkers_piercing_fangs = false;
    bool secrets_of_the_unblinking_vigil = false;
    bool soulforge_embers = false;
    bool surging_shots = false;
    bool wildfire_cluster = false;
    // These four ride a covenant ability, so they only do anything when the
    // matching covenant is chosen as well.
    bool bag_of_munitions = false;
    bool elder_antlers = false;
    bool pact_of_the_soulstalkers = false;
    bool pouch_of_razor_fragments = false;
  } shadowlands_legacy;

  struct cooldowns_t
  {
    cooldown_t* kill_shot;
    
    cooldown_t* aimed_shot;
    cooldown_t* rapid_fire;
    cooldown_t* explosive_shot;
    cooldown_t* trueshot;
    cooldown_t* volley;
    cooldown_t* salvo;
    
    cooldown_t* dire_beast;
    cooldown_t* kill_command;
    cooldown_t* wild_thrash;

    cooldown_t* barbed_shot;
    cooldown_t* bestial_wrath;

    cooldown_t* wildfire_bomb;
    cooldown_t* harpoon;
    cooldown_t* boomstick;
    cooldown_t* strike_as_one;
    cooldown_t* takedown;

    cooldown_t* black_arrow;
    cooldown_t* bleak_powder;
  } cooldowns;

  struct gains_t
  {
    gain_t* legacy_aspect_of_the_wild;
    gain_t* barbed_shot;
    gain_t* pack_tactics;
    gain_t* invigorating_pulse;
    gain_t* serpentine_strikes;
    gain_t* lethal_barbs;
    gain_t* shrapnel_bomb;
    gain_t* disruptive_rounds;
    // BracketSim legacy compatibility: Nesingwary's Trapping Apparatus (7004).
    gain_t* legacy_nesingwarys_apparatus;
  } gains;

  struct procs_t
  {
    proc_t* snakeskin_quiver;
    proc_t* dire_command;

    proc_t* deathblow;

    proc_t* windrunner_quiver;
    proc_t* eagles_mark;

    proc_t* dire_beast_spawn;
    proc_t* dark_minion_spawn;
    proc_t* dark_hound_spawn;
  } procs;

  struct rppm_t
  {
    real_ppm_t* wildfire_imbuement;

    real_ppm_t* lethal_barbs;

    real_ppm_t* corpsecaller;

    real_ppm_t* let_fly;

    real_ppm_t* void_claws;
  } rppm;

  struct accumulated_rngs_t
  {
    accumulated_rng_t* dire_command;
  } accumulated_rng;

  struct talents_t
  {
    // Hunter Tree
    spell_data_ptr_t rejuvenating_winds; //Utility talent, won't implement
    spell_data_ptr_t survival_of_the_fittest; //Utility talent, won't implement
    spell_data_ptr_t posthaste; //Utility talent, won't implement

    spell_data_ptr_t natural_mending; //Utility talent, won't implement
    spell_data_ptr_t padded_armor; //Utility talent, won't implement
    spell_data_ptr_t hunters_avoidance; //Utility talent, won't implement

    spell_data_ptr_t wilderness_medicine; //Utility talent, won't implement
    spell_data_ptr_t combat_experience;
    spell_data_ptr_t improved_aspect_of_the_cheetah; //Utility talent, won't implement
    spell_data_ptr_t concussive_shot; //Not implemented - probably not needed

    spell_data_ptr_t precision_strikes;
    spell_data_ptr_t counter_shot;
    spell_data_ptr_t muzzle;
    spell_data_ptr_t serrated_tips;

    spell_data_ptr_t tranquilizing_shot; //Not implemented - probably not needed
    spell_data_ptr_t pathfinding; //Utility talent, won't implement
    spell_data_ptr_t disruptive_rounds;
    spell_data_ptr_t improved_feign_death; //Utility talent, won't implement
    spell_data_ptr_t misdirection; //Utility talent, won't implement

    spell_data_ptr_t kodo_tranquilizer; //Utility talent, won't implement
    spell_data_ptr_t devilsaur_tranquilizer; //Utility talent, won't implement
    spell_data_ptr_t kindling_flare; //Utility talent, won't implement
    spell_data_ptr_t trigger_finger;
    spell_data_ptr_t tar_trap;
    spell_data_ptr_t scare_beast; //Utility talent, won't implement
    spell_data_ptr_t touch_of_grass;
    spell_data_ptr_t camouflage; //Utility talent, won't implement
    spell_data_ptr_t no_hard_feelings; //Utility talent, won't implement

    spell_data_ptr_t improved_aspect_of_the_turtle; //Utility talent, won't implement
    spell_data_ptr_t specialized_arsenal;
    spell_data_ptr_t scouts_instincts; //Utility talent, won't implement

    spell_data_ptr_t shell_wall; //Utility talent, won't implement
    spell_data_ptr_t intimidation; //Utility talent, won't implement
    spell_data_ptr_t improved_snaring; //Utility talent, won't implement
    spell_data_ptr_t lone_survivor; //Utility talent, won't implement
    spell_data_ptr_t catlike_reflexes; //Utility talent, won't implement
    spell_data_ptr_t binding_shot; //Utility talent, won't implement
    spell_data_ptr_t trailblazer; //Utility talent, won't implement
    spell_data_ptr_t moment_of_opportunity; //Utility talent, won't implement

    spell_data_ptr_t cold_feet; //Utility talent, won't implement
    spell_data_ptr_t territorial_instincts; //Utility talent, won't implement
    spell_data_ptr_t guttural_roar; //Utility talent, won't implement
    spell_data_ptr_t born_to_be_wild; //Utility talent, won't implement
    spell_data_ptr_t keen_eyesight;
    spell_data_ptr_t tar_coated_bindings; //Utility talent, won't implement
    spell_data_ptr_t horsehair_tether; //Utility talent, won't implement
    spell_data_ptr_t improved_traps; //Utility talent, won't implement

    spell_data_ptr_t emergency_salve; //Utility talent, won't implement
    spell_data_ptr_t roar_of_sacrifice; //Utility talent, won't implement
    spell_data_ptr_t guardians_hide; //Utility talent, won't implement
    spell_data_ptr_t unnatural_causes;
    spell_data_ptr_t unnatural_causes_debuff;

    spell_data_ptr_t deathblow_buff;
    
    // Beast Mastery Tree
    spell_data_ptr_t kill_command_bm_player;
    spell_data_ptr_t kill_command_bm_pet;

    spell_data_ptr_t animal_companion;
    spell_data_ptr_t solitary_companion;
    spell_data_ptr_t barbed_shot;
    spell_data_ptr_t barbed_shot_buff;

    spell_data_ptr_t alpha_predator;
    spell_data_ptr_t dire_beast;
    spell_data_ptr_t stomp;
    spell_data_ptr_t stomp_dmg;
    spell_data_ptr_t war_orders;

    spell_data_ptr_t wild_thrash_player;
    spell_data_ptr_t wild_thrash_pet;
    spell_data_ptr_t bestial_wrath;
    spell_data_ptr_t cobra_shot;
    spell_data_ptr_t cobra_shot_data;

    spell_data_ptr_t beast_cleave;
    spell_data_ptr_t scent_of_blood;
    spell_data_ptr_t thundering_hooves;
    spell_data_ptr_t go_for_the_throat;

    spell_data_ptr_t laceration;
    spell_data_ptr_t laceration_driver;
    spell_data_ptr_t laceration_bleed;
    spell_data_ptr_t kill_cleave;
    spell_data_ptr_t training_expert;
    spell_data_ptr_t the_beast_within;
    spell_data_ptr_t thrill_of_the_hunt;
    spell_data_ptr_t pack_tactics;
    spell_data_ptr_t pack_tactics_energize;
    spell_data_ptr_t barbed_scales;

    spell_data_ptr_t aspect_of_the_beast;
    spell_data_ptr_t dire_cleave;
    spell_data_ptr_t dire_command;
    spell_data_ptr_t jagged_wounds;
    spell_data_ptr_t serpentine_strikes;
    spell_data_ptr_t serpentine_strikes_energize;
    spell_data_ptr_t snakeskin_quiver;
    spell_data_ptr_t cobra_senses;

    spell_data_ptr_t dire_frenzy;
    spell_data_ptr_t frenzy;
    spell_data_ptr_t killer_instinct;

    spell_data_ptr_t brutal_companion;
    spell_data_ptr_t huntmasters_call;
    spell_data_ptr_t razor_sharp;
    spell_data_ptr_t bloodshed;
    spell_data_ptr_t bloodshed_dot;
    spell_data_ptr_t savagery_bm;
    spell_data_ptr_t killer_cobra;
    spell_data_ptr_t master_handler;

    spell_data_ptr_t wildspeaker;
    spell_data_ptr_t wildspeaker_kill_command;
    spell_data_ptr_t wildspeaker_bestial_wrath;
    spell_data_ptr_t bloody_frenzy;
    spell_data_ptr_t bloody_frenzy_buff;
    spell_data_ptr_t piercing_fangs;

    spell_data_ptr_t natures_ally_1;
    spell_data_ptr_t natures_ally_1_summon;
    spell_data_ptr_t natures_ally_2;
    spell_data_ptr_t natures_ally_3;
    spell_data_ptr_t natures_ally_3_buff;

    // Marksmanship Tree
    spell_data_ptr_t aimed_shot;

    spell_data_ptr_t rapid_fire;
    spell_data_ptr_t rapid_fire_tick;
    spell_data_ptr_t rapid_fire_energize;
    spell_data_ptr_t precise_shots;
    spell_data_ptr_t precise_shots_buff;

    spell_data_ptr_t quick_draw; //TODO implement move speed buff?
    spell_data_ptr_t avian_specialization;
    spell_data_ptr_t unbreakable_bond;
    spell_data_ptr_t lock_and_load; // TODO how does its blp work
    spell_data_ptr_t lock_and_load_buff;

    spell_data_ptr_t surging_shots;
    spell_data_ptr_t tenacious;  // Utility talent, won't implement
    spell_data_ptr_t cunning;    // Utility talent, won't implement
    spell_data_ptr_t penetrating_shots;
    spell_data_ptr_t trick_shots;
    spell_data_ptr_t trick_shots_data;
    spell_data_ptr_t trick_shots_buff;
    spell_data_ptr_t aspect_of_the_hydra;

    spell_data_ptr_t obsidian_arrowhead;
    spell_data_ptr_t on_target;
    spell_data_ptr_t no_scope;
    spell_data_ptr_t explosive_shot;
    spell_data_ptr_t explosive_shot_cleave;
    spell_data_ptr_t light_ammo;

    spell_data_ptr_t kill_shot;
    spell_data_ptr_t trueshot;
    spell_data_ptr_t tactical_reload;
    spell_data_ptr_t unstable_trigger;
    spell_data_ptr_t unstable_trigger_buff;
    spell_data_ptr_t precision_detonation;
    spell_data_ptr_t critical_precision;

    spell_data_ptr_t deathblow;
    spell_data_ptr_t death_bringer_buff;
    spell_data_ptr_t deadeye;
    spell_data_ptr_t bullseye;
    spell_data_ptr_t bullseye_buff;
    spell_data_ptr_t feathered_frenzy;
    spell_data_ptr_t master_marksman;
    spell_data_ptr_t master_marksman_bleed;
    spell_data_ptr_t eagles_accuracy;

    spell_data_ptr_t unmatched_precision;
    spell_data_ptr_t calling_the_shots;
    spell_data_ptr_t unerring_vision;
    spell_data_ptr_t small_game_hunter;

    spell_data_ptr_t focused_aim;
    spell_data_ptr_t bulletstorm;
    spell_data_ptr_t bulletstorm_buff;
    spell_data_ptr_t tensile_bowstring;
    spell_data_ptr_t volley;
    spell_data_ptr_t volley_data;
    spell_data_ptr_t volley_dmg;
    spell_data_ptr_t focus_fire;
    spell_data_ptr_t focus_fire_buff;

    spell_data_ptr_t windrunner_quiver;
    spell_data_ptr_t accuracy_by_volume;
    spell_data_ptr_t salvo;
    spell_data_ptr_t blood_fletching;
    spell_data_ptr_t blood_fletching_damage;
    spell_data_ptr_t blood_fletching_debuff;

    spell_data_ptr_t take_aim_1;
    spell_data_ptr_t take_aim_2;
    spell_data_ptr_t take_aim_3;
    spell_data_ptr_t spotters_mark_rapid_fire_debuff;

    // Survival Tree
    spell_data_ptr_t kill_command_sv_player;
    spell_data_ptr_t kill_command_sv_pet;

    spell_data_ptr_t wildfire_bomb;
    spell_data_ptr_t wildfire_bomb_data;
    spell_data_ptr_t wildfire_bomb_dmg;
    spell_data_ptr_t wildfire_bomb_dot;
    spell_data_ptr_t raptor_strike;
    spell_data_ptr_t raptor_strike_eagle;

    spell_data_ptr_t raptor_swipe_1;
    spell_data_ptr_t raptor_swipe_2;
    spell_data_ptr_t raptor_swipe_3;
    spell_data_ptr_t raptor_swipe_spell;
    spell_data_ptr_t raptor_swipe_buff;

    spell_data_ptr_t guerrilla_tactics;
    spell_data_ptr_t tip_of_the_spear;
    spell_data_ptr_t tip_of_the_spear_buff;
    spell_data_ptr_t tip_of_the_spear_boomstick_buff;
    spell_data_ptr_t tip_of_the_spear_chakram_buff;

    spell_data_ptr_t lunge;
    spell_data_ptr_t boomstick;
    spell_data_ptr_t strike_as_one;
    spell_data_ptr_t strike_as_one_dmg;

    spell_data_ptr_t shrapnel_bomb;
    spell_data_ptr_t shrapnel_bomb_bleed;
    spell_data_ptr_t shrapnel_bomb_buff;
    spell_data_ptr_t flamebreak;
    spell_data_ptr_t bloodseeker;
    spell_data_ptr_t quick_reload;
    spell_data_ptr_t flankers_advantage;
    spell_data_ptr_t sic_em;
    spell_data_ptr_t sic_em_bleed;
    spell_data_ptr_t two_against_many;

    spell_data_ptr_t mongoose_fury;
    spell_data_ptr_t mongoose_fury_buff;
    spell_data_ptr_t mongoose_rounds;
    spell_data_ptr_t wildfire_shells;
    spell_data_ptr_t shellshock;
    spell_data_ptr_t primal_surge;

    spell_data_ptr_t bloody_claws;
    spell_data_ptr_t wallop;
    spell_data_ptr_t wallop_buff;
    spell_data_ptr_t improved_wildfire_bomb;
    spell_data_ptr_t bonding;
    spell_data_ptr_t sweeping_spear;
    spell_data_ptr_t vulnerability;
    spell_data_ptr_t blackrock_munitions;
    spell_data_ptr_t outland_venom;
    spell_data_ptr_t outland_venom_debuff;

    spell_data_ptr_t explosives_expert;
    spell_data_ptr_t takedown;
    spell_data_ptr_t takedown_energize;
    spell_data_ptr_t takedown_dmg;
    spell_data_ptr_t takedown_pet;
    spell_data_ptr_t killer_companion;

    spell_data_ptr_t bombardier;
    spell_data_ptr_t twin_fangs;
    spell_data_ptr_t savagery_sv;
    spell_data_ptr_t wildfire_infusion;

    spell_data_ptr_t grenade_juggler;
    spell_data_ptr_t grenade_juggler_buff;
    spell_data_ptr_t wildfire_imbuement;
    spell_data_ptr_t wildfire_imbuement_dmg;
    spell_data_ptr_t wildfire_imbuement_buff;
    spell_data_ptr_t flanked;
    spell_data_ptr_t lethal_calibration;
    spell_data_ptr_t razor_edge;

    // Dark Ranger
    spell_data_ptr_t black_arrow;
    spell_data_ptr_t black_arrow_spell;
    spell_data_ptr_t black_arrow_dot;
    
    spell_data_ptr_t bleak_arrows;
    spell_data_ptr_t bleak_arrows_spell;
    spell_data_ptr_t soul_drinker;
    spell_data_ptr_t bleak_powder;
    spell_data_ptr_t bleak_powder_spell;
    spell_data_ptr_t corpsecaller;
    spell_data_ptr_t corpsecaller_minion_summon;
    spell_data_ptr_t corpsecaller_hound_summon;

    spell_data_ptr_t ebon_bowstring;
    spell_data_ptr_t through_the_eyes;
    spell_data_ptr_t smoke_screen; //Utility talent, won't implement
    spell_data_ptr_t dark_chains; //Utility talent, won't implement
    spell_data_ptr_t shadow_dagger; //Utility talent, won't implement
    spell_data_ptr_t wailing_dead;
    spell_data_ptr_t wailing_arrow;
    spell_data_ptr_t wailing_arrow_buff;
    spell_data_ptr_t wailing_arrow_damage;

    spell_data_ptr_t blighted_quiver;
    spell_data_ptr_t banshees_mark;
    spell_data_ptr_t the_bell_tolls;
    spell_data_ptr_t umbral_reach;
    spell_data_ptr_t pact_of_the_hollow;

    spell_data_ptr_t withering_fire;
    spell_data_ptr_t withering_fire_black_arrow;
    spell_data_ptr_t withering_fire_buff;

    // Pack Leader
    spell_data_ptr_t howl_of_the_pack_leader;
    spell_data_ptr_t howl_of_the_pack_leader_wyvern_ready_buff;
    spell_data_ptr_t howl_of_the_pack_leader_boar_ready_buff;
    spell_data_ptr_t howl_of_the_pack_leader_bear_ready_buff;
    spell_data_ptr_t howl_of_the_pack_leader_cooldown_buff;
    spell_data_ptr_t howl_of_the_pack_leader_wyvern_summon;
    spell_data_ptr_t howl_of_the_pack_leader_wyvern_buff;
    spell_data_ptr_t howl_of_the_pack_leader_boar_charge_trigger;
    spell_data_ptr_t howl_of_the_pack_leader_boar_charge_impact;
    spell_data_ptr_t howl_of_the_pack_leader_boar_charge_cleave;
    spell_data_ptr_t howl_of_the_pack_leader_bear_summon;
    spell_data_ptr_t howl_of_the_pack_leader_bear_buff;
    spell_data_ptr_t howl_of_the_pack_leader_bear_bleed;

    spell_data_ptr_t pack_mentality;
    spell_data_ptr_t dire_summons;
    spell_data_ptr_t better_together;
    spell_data_ptr_t slicked_shoes; //Utility talent, won't implement
    spell_data_ptr_t masterful_call; //Utility talent, won't implement

    spell_data_ptr_t ursine_fury;
    spell_data_ptr_t dire_beast_summon;
    spell_data_ptr_t sharpened_claws;
    spell_data_ptr_t fury_of_the_wyvern;
    spell_data_ptr_t hogstrider;
    spell_data_ptr_t hogstrider_buff;
    spell_data_ptr_t lethal_barbs;
    spell_data_ptr_t lethal_barbs_energize;

    spell_data_ptr_t no_mercy;
    spell_data_ptr_t shell_cover; //Utility talent, won't implement
    spell_data_ptr_t hoof_and_blade;
    spell_data_ptr_t wyverns_gaze;
    spell_data_ptr_t sharpened_fangs;
    
    spell_data_ptr_t stampede;
    spell_data_ptr_t stampede_incoming_buff;
    spell_data_ptr_t stampede_trigger;
    spell_data_ptr_t stampede_dmg;
    
    // Sentinel
    spell_data_ptr_t sentinel;
    spell_data_ptr_t sentinels_mark;

    spell_data_ptr_t dont_look_back; //Utility talent, won't implement
    spell_data_ptr_t moons_blessing;
    spell_data_ptr_t sanctified_armaments;
    spell_data_ptr_t sanctified_armaments_dot;
    spell_data_ptr_t moonlight_chakram;
    spell_data_ptr_t moonlight_chakram_spell;
    spell_data_ptr_t moonlight_chakram_damage;
    spell_data_ptr_t moonlight_chakram_buff;

    spell_data_ptr_t stargazer;
    spell_data_ptr_t stargazer_buff;
    spell_data_ptr_t open_fire;
    spell_data_ptr_t cant_miss_wont_miss;
    spell_data_ptr_t invigorating_pulse;
    spell_data_ptr_t twilight_requiem;
    spell_data_ptr_t twilight_requiem_damage;
    spell_data_ptr_t stalk_and_strike;

    spell_data_ptr_t arcane_talons;
    spell_data_ptr_t lunar_calling;
    spell_data_ptr_t conditioning; //Utility talent, won't implement
    spell_data_ptr_t scouts_vigil; //Utility talent, won't implement
    spell_data_ptr_t radiant_edge;

    spell_data_ptr_t lunar_storm;
    spell_data_ptr_t lunar_storm_dmg;
  } talents;

  // Specialization Spells
  struct specs_t
  {
    spell_data_ptr_t pet_damage; // 2026-02-03: Generic "Pet Damage" buff, used as a tuning knob for Dire Beasts
    spell_data_ptr_t hunter;
    spell_data_ptr_t beast_mastery_hunter;
    spell_data_ptr_t marksmanship_hunter;
    spell_data_ptr_t survival_hunter;

    spell_data_ptr_t auto_shot;
    spell_data_ptr_t freezing_trap;
    spell_data_ptr_t arcane_shot;
    spell_data_ptr_t steady_shot;
    spell_data_ptr_t steady_shot_energize;
    spell_data_ptr_t flare;
    spell_data_ptr_t call_pet;

    // SV
    spell_data_ptr_t aspect_of_the_eagle;
    spell_data_ptr_t harpoon;
    spell_data_ptr_t hatchet_toss;

    // MM
    spell_data_ptr_t multishot;
    spell_data_ptr_t spotters_mark_data;
    spell_data_ptr_t spotters_mark_debuff;
  } specs;

  struct mastery_spells_t
  {
    spell_data_ptr_t master_of_beasts; // BM
    spell_data_ptr_t sniper_training; // MM
    spell_data_ptr_t spirit_bond; // SV
    spell_data_ptr_t spirit_bond_buff;
  } mastery;

  struct {
    action_t* barbed_shot = nullptr;
    action_t* snakeskin_quiver = nullptr;
    action_t* laceration = nullptr;

    action_t* boar_charge = nullptr;

    action_t* lunar_storm = nullptr;

    action_t* stampede = nullptr;

    action_t* let_fly = nullptr;
    action_t* cobra_cleave = nullptr;

    action_t* legacy_wild_spirits_proc = nullptr;
    action_t* legacy_serpent_sting = nullptr;  // Serpentstalker's Trickery
    action_t* void_shot = nullptr;
    action_t* twilight_rot = nullptr;
    action_t* twilight_nova = nullptr;
  } actions;

  cdwaste::player_data_t cd_waste;

  struct {
    events::tar_trap_aoe_t* tar_trap_aoe = nullptr;
    event_t* current_volley = nullptr;
    howl_of_the_pack_leader_beast howl_of_the_pack_leader_next_beast = WYVERN;
    timespan_t fury_of_the_wyvern_extension = 0_s;
    bool fury_of_the_wyvern_extendable = false;
    player_t* aspect_of_the_hydra_target = nullptr;
  } state;

  struct options_t {
    std::string summon_pet_str = "duck";
    timespan_t pet_attack_speed = 2_s;
    timespan_t pet_basic_attack_delay = 0.15_s;
    bool max_prio_damage = true;
  } options;

  // BracketSim (1 Nov 2026): Ashtongue Talisman of Swiftness (32487) - "Your Steady Shot has a 15% chance to grant you
  // $40487s1 attack power for $40487d" (40485 / Deadly Aim 40487, scaled by the item's level; one attack power effect).
  buff_t* bracketsim_deadly_aim = nullptr;

  hunter_t( sim_t* sim, util::string_view name, race_e r = RACE_NONE ) :
    player_t( sim, HUNTER, name, r ),
    pets( this ),
    buffs(),
    cooldowns(),
    gains(),
    procs()
  {
    cooldowns.kill_shot       = get_cooldown( "kill_shot" );

    cooldowns.aimed_shot                = get_cooldown( "aimed_shot" );
    cooldowns.rapid_fire                = get_cooldown( "rapid_fire" );
    cooldowns.explosive_shot            = get_cooldown( "explosive_shot" );
    cooldowns.trueshot                  = get_cooldown( "trueshot" );
    cooldowns.volley                    = get_cooldown( "volley" );
    cooldowns.salvo                     = get_cooldown( "salvo_icd" );
    
    cooldowns.kill_command  = get_cooldown( "kill_command" );
    cooldowns.barbed_shot   = get_cooldown( "barbed_shot" );
    cooldowns.bestial_wrath = get_cooldown( "bestial_wrath" );
    cooldowns.dire_beast    = get_cooldown( "dire_beast" );
    cooldowns.wild_thrash   = get_cooldown( "wild_thrash" );

    cooldowns.wildfire_bomb       = get_cooldown( "wildfire_bomb" );
    cooldowns.harpoon             = get_cooldown( "harpoon" );
    cooldowns.boomstick           = get_cooldown( "boomstick" );
    cooldowns.strike_as_one       = get_cooldown( "strike_as_one" );
    cooldowns.takedown            = get_cooldown( "takedown" );

    cooldowns.black_arrow = get_cooldown( "black_arrow" );
    cooldowns.bleak_powder = get_cooldown( "bleak_powder_icd" );

    base_gcd = 1.5_s;

    resource_regeneration = regen_type::DYNAMIC;
    regen_caches[ CACHE_HASTE ] = true;
    regen_caches[ CACHE_ATTACK_HASTE ] = true;
  }

  // Character Definition
  void init() override;
  void init_spells() override;
  void init_base_stats() override;
  void create_actions() override;
  void create_buffs() override;
  void init_gains() override;
  // BracketSim legacy compatibility: Nesingwary's Trapping Apparatus (7004).
  double resource_regen_per_second( resource_e r ) const override;
  void init_position() override;
  void init_procs() override;
  void init_rng() override;
  void init_scaling() override;
  void init_assessors() override;
  void init_action_list() override;
  void init_blizzard_action_list() override;
  parsed_assisted_combat_rule_t parse_assisted_combat_rule( const assisted_combat_rule_data_t& rule, const assisted_combat_step_data_t& step ) const override;
  std::vector<std::string> action_names_from_spell_id( unsigned int spell_id ) const override;
  void parse_assisted_combat_step( const assisted_combat_step_data_t& step, action_priority_list_t* assisted_combat ) override;
  void init_special_effects() override;
  void init_finished() override;
  void reset() override;
  // BracketSim legacy compatibility: Vision of Perfection.
  void vision_of_perfection_proc() override;
  // BracketSim legacy compatibility: Secrets of the Unblinking Vigil.
  void trigger_legacy_unblinking_vigil();
  void merge( player_t& other ) override;
  void arise() override;
  void combat_begin() override;
  bool validate_actor() override;

  void datacollection_begin() override;
  void datacollection_end() override;

  double composite_attribute_multiplier( attribute_e ) const override;
  double composite_melee_crit_chance() const override;
  double composite_spell_crit_chance() const override;
  double composite_rating_multiplier( rating_e ) const override;
  double composite_melee_auto_attack_speed() const override;
  double composite_player_critical_damage_multiplier( const action_state_t*, school_e ) const override;
  double composite_player_multiplier( school_e school ) const override;
  double composite_player_target_multiplier( player_t* target, school_e school ) const override;
  double composite_player_target_crit_chance( player_t* target ) const override;
  double composite_player_pet_damage_multiplier( const action_state_t*, bool ) const override;
  double composite_player_target_pet_damage_multiplier( player_t* target, bool guardian ) const override;
  double composite_leech() const override;
  double matching_gear_multiplier( attribute_e attr ) const override;
  double stacking_movement_modifier() const override;
  void invalidate_cache( cache_e ) override;
  void regen( timespan_t periodicity ) override;
  double resource_gain( resource_e resource_type, double amount, gain_t* g = nullptr, action_t* a = nullptr ) override;
  void create_options() override;
  std::unique_ptr<expr_t> create_expression( util::string_view expression_str ) override;
  std::unique_ptr<expr_t> create_action_expression( action_t&, util::string_view expression_str ) override;
  action_t* create_action( util::string_view name, util::string_view options ) override;
  pet_t* create_pet( util::string_view name, util::string_view type ) override;
  void create_pets() override;
  double resource_loss( resource_e resource_type, double amount, gain_t* g = nullptr, action_t* a = nullptr ) override;
  resource_e primary_resource() const override { return RESOURCE_FOCUS; }
  role_e primary_role() const override { return ROLE_ATTACK; }
  stat_e convert_hybrid_stat( stat_e s ) const override;
  std::string create_profile( save_e ) override;
  void copy_from( player_t* source ) override;
  void moving() override;
  void acquire_target( retarget_source event, player_t* context ) override;

  std::string default_potion() const override { return hunter_apl::potion( this ); }
  std::string default_flask() const override { return hunter_apl::flask( this ); }
  std::string default_food() const override { return hunter_apl::food( this ); }
  std::string default_rune() const override { return hunter_apl::rune( this ); }
  std::string default_temporary_enchant() const override { return hunter_apl::temporary_enchant( this ); }

  target_specific_t<hunter_td_t> target_data;

  const hunter_td_t* find_target_data( const player_t* target ) const override
  {
    return target_data[ target ];
  }

  hunter_td_t* get_target_data( player_t* target ) const override
  {
    hunter_td_t*& td = target_data[target];
    if ( !td ) td = new hunter_td_t( target, const_cast<hunter_t*>( this ) );
    return td;
  }

  std::vector<action_t*> background_actions;

  template <typename T, typename... Ts>
  T* get_background_action( util::string_view n, Ts&&... args )
  {
    auto it = range::find( background_actions, n, &action_t::name_str );
    if ( it != background_actions.cend() )
      return dynamic_cast<T*>( *it );

    auto action = new T( n, this, std::forward<Ts>( args )... );
    action -> background = true;
    background_actions.push_back( action );
    return action;
  }

  void trigger_bloodseeker_update();
  int ticking_dots( player_t* target );
  void trigger_outland_venom_update();
  void consume_trick_shots();
  void trigger_deathblow( bool activated = false );
  void trigger_lunar_storm( player_t* target );
  void consume_precise_shots();
  void trigger_eagles_mark( player_t* target, bool sentinel, bool force = false );
  void legacy_trigger_wild_spirits( const action_state_t* s );
  bool consume_howl_of_the_pack_leader( player_t* target );
  void trigger_howl_of_the_pack_leader();
  void trigger_natures_ally_3();
  void trigger_huntmasters_call();
  void spawn_dire_beast( timespan_t base_duration, bool force_hound = false );
  player_t* get_hydra_target( player_t* target );
};

// Template for common hunter action code.
template <class Base>
struct hunter_action_t: public Base
{
private:
  using ab = Base;
public:

  bool track_cd_waste;
  maybe_bool decrements_tip_of_the_spear;
  double dire_beast_chance = 0;
  // BracketSim legacy: does this action proc Wild Spirits (upstream shadowlands rule, from the aura's proc flags).
  maybe_bool legacy_triggers_wild_spirits;

  struct {
    // Hunter
    // TODO 26/4/25: possibly entirely scripted now, now that the passive mods are gone we know the target debuff 459529 should be ignored by 
    // residual bleeds but they see behavior identical to normal dots: 10% is correctly applied outside of execute but in execute range a final
    // value of about 15.23% is seen now, so using the same assumed behavior of the bleed mods originally, execute range simply applies another 4.76% mod
    damage_affected_by unnatural_causes;

    // Beast Mastery
    bool legacy_aspect_of_the_wild = false;
    damage_affected_by bestial_wrath;
    damage_affected_by master_of_beasts;

    // Marksmanship
    bool trueshot_crit_damage_bonus = false;
    bool bullseye_crit_chance = false;
    damage_affected_by lone_wolf;
    damage_affected_by sniper_training;

    // Survival
    bool outland_venom = false;
    damage_affected_by spirit_bond;
    damage_affected_by tip_of_the_spear;
    damage_affected_by mongoose_fury;
    damage_affected_by wallop;
    damage_affected_by takedown;

    // Sentinel
    damage_affected_by sentinels_mark;
    bool stargazer = false;

    // Pack Leader
    damage_affected_by wyverns_cry;

    // Dark Ranger
  } affected_by;

  cdwaste::action_data_t* cd_waste = nullptr;

  hunter_action_t( util::string_view n, hunter_t* p, const spell_data_t* s ):
    ab( n, p, s ),
    track_cd_waste( s -> cooldown() > 0_ms || s -> charge_cooldown() > 0_ms )
  {
    ab::special = true;

    affected_by.unnatural_causes = parse_damage_affecting_aura( this, p->talents.unnatural_causes_debuff );
    
    affected_by.sniper_training = parse_damage_affecting_aura( this, p->mastery.sniper_training );
    affected_by.trueshot_crit_damage_bonus = check_affected_by( this, p->talents.trueshot->effectN( 4 ) );
    affected_by.bullseye_crit_chance = check_affected_by( this, p->talents.bullseye->effectN( 1 ).trigger()->effectN( 1 ) );

    affected_by.bestial_wrath = parse_damage_affecting_aura( this, p->talents.bestial_wrath );
    affected_by.master_of_beasts = parse_damage_affecting_aura( this, p->mastery.master_of_beasts );

    // Aspect of the Wild's retired BFA aura affected Hunter family flag 1.
    // The current DBC no longer carries spell 193530, but current Hunter
    // actions retain that family flag, so keep the original applicability
    // rather than granting the effect to racials, items, or generic actions.
    affected_by.legacy_aspect_of_the_wild = ab::data().ok() && ab::data().class_flag( 1 );

    affected_by.spirit_bond = parse_damage_affecting_aura( this, p->mastery.spirit_bond );
    affected_by.tip_of_the_spear = parse_damage_affecting_aura( this, p->talents.tip_of_the_spear_buff );
    affected_by.outland_venom = check_affected_by( this, p->talents.outland_venom_debuff->effectN( 1 ) );
    affected_by.mongoose_fury = parse_damage_affecting_aura( this, p->talents.mongoose_fury_buff );
    affected_by.wallop = parse_damage_affecting_aura( this, p->talents.wallop_buff );
    affected_by.takedown = parse_damage_affecting_aura( this, p->talents.takedown );

    affected_by.sentinels_mark = parse_damage_affecting_aura( this, p->talents.sentinels_mark );
    affected_by.stargazer      = check_affected_by( this, p->talents.stargazer_buff->effectN( 1 ) );

    affected_by.wyverns_cry = parse_damage_affecting_aura( this, p->talents.howl_of_the_pack_leader_wyvern_buff );
  }

  hunter_t* p()             { return static_cast<hunter_t*>( ab::player ); }
  const hunter_t* p() const { return static_cast<hunter_t*>( ab::player ); }

  hunter_td_t* td( player_t* t ) { return p() -> get_target_data( t ); }
  const hunter_td_t* td( player_t* t ) const { return p() -> get_target_data( t ); }
  const hunter_td_t* find_td( const player_t* t ) const { return p() -> find_target_data( t ); }

  void init() override
  {
    ab::init();

    if ( track_cd_waste )
      cd_waste = p() -> cd_waste.get( this );

    // BracketSim legacy (27 Sep 2026): Wild Spirits procs from every harmful, hitting, callback-carrying,
    // non-proc action whose proc type its aura (328837) accepts - upstream's shadowlands rule.
    if ( p()->legacy_covenant.wild_spirits->ok() )
    {
      if ( legacy_triggers_wild_spirits.is_none() )
      {
        const spell_data_t* aura = p()->find_spell( 328837 );
        legacy_triggers_wild_spirits = ab::harmful && ab::may_hit && ab::callbacks && !ab::proc &&
                                       ( aura->proc_flags() & ( UINT64_C( 1 ) << ab::proc_type() ) );
      }
    }
    else
    {
      legacy_triggers_wild_spirits = false;
    }

    if ( p()->talents.tip_of_the_spear.ok() )
    {
      if ( decrements_tip_of_the_spear.is_none() )
        decrements_tip_of_the_spear = affected_by.tip_of_the_spear.direct > 0;
    }
    else
    {
      decrements_tip_of_the_spear = false;
    }

    if ( p()->talents.dire_beast.ok() )
    {
      if ( dire_beast_chance == 0 )
      {
        for ( size_t i = 1; i <= ab::data().effect_count(); i++ )
        {
          if ( ab::data().effectN( i ).subtype() == effect_subtype_t::A_PERIODIC_DAMAGE &&
            ab::data().get_school_type() == SCHOOL_PHYSICAL &&
            ( ab::data().effectN( i ).mechanic() == MECHANIC_BLEED || ab::data().mechanic() == MECHANIC_BLEED ) )
          {
            dire_beast_chance = p()->talents.dire_beast->effectN( 1 ).percent();
            break;
          }
        }
      }
    }

    if ( decrements_tip_of_the_spear )
      ab::sim->print_debug( "{} action {} set to decrement Tip of the Spear", ab::player->name(), ab::name() );

    if ( dire_beast_chance > 0 )
      ab::sim->print_debug( "{} action {} set to trigger Dire Beast with {}% chance", ab::player->name(), ab::name(), dire_beast_chance * 100 );
  }

  timespan_t gcd() const override
  {
    timespan_t g = ab::gcd();

    if ( g == 0_ms )
      return g;

    // BFA Aspect of the Wild reduced the base GCD of affected Hunter actions
    // by 200 ms before haste. The aura was removed from the current DBC, so
    // reproduce its original family-mask behavior explicitly.
    if ( affected_by.legacy_aspect_of_the_wild && p()->buffs.legacy_aspect_of_the_wild->check() )
    {
      g = ab::trigger_gcd - 200_ms;
      if ( ab::gcd_type != gcd_haste_type::NONE )
        g *= ab::composite_haste();
    }

    if ( g < ab::min_gcd )
      g = ab::min_gcd;

    return g;
  }

  void execute() override
  {
    ab::execute();

    if ( affected_by.wallop.direct )
      p()->buffs.wallop->expire();
  }

  void impact( action_state_t* s ) override
  {
    ab::impact( s );

    if ( legacy_triggers_wild_spirits )
      p()->legacy_trigger_wild_spirits( s );

    // Tip removal and effects are triggered on impact but only once
    if ( decrements_tip_of_the_spear && s->chain_target == 0 && p()->buffs.tip_of_the_spear->check() )
    {
      p()->buffs.tip_of_the_spear->decrement();
      p()->buffs.stargazer->trigger();

      // 2026-07-24: Tipped Wildfire Bombs can trigger an additional mark after consuming one so make an event.
      player_t* mark_target = s->target;
      make_event( p()->sim, [ this, mark_target ]() { p()->trigger_eagles_mark( mark_target, true ); } );

      if ( p()->cooldowns.strike_as_one->up() )
      {
        // BracketSim: the ACTION has to exist, not just the pet.
        //
        // `pet->actions.strike_as_one` is only created when the Strike as One
        // talent is taken (see hunter_main_pet_t::init_action_list), while the
        // cooldown it is guarded by is created unconditionally and so is always
        // up. A hunter who takes Tip of the Spear WITHOUT Strike as One therefore
        // dereferenced a null action here on the first Raptor Strike impact.
        //
        // At level 30 that is every Survival hunter: Strike as One is deeper in
        // the tree than the points available, so Tip of the Spear - a core
        // Survival talent - crashed the sim every time it was tried. The talent
        // search read that as "the engine will not take it", struck it off, and
        // finished four points short of budget; the gear stage then refused the
        // short loadout and the cell was lost entirely.
        if ( auto pet = p()->pets.main; pet && pet->actions.strike_as_one )
        {
          pet->actions.strike_as_one->execute_on_target( p()->target );
          p()->cooldowns.strike_as_one->start();
        }
      }
    }
  }

  double composite_da_multiplier( const action_state_t* s ) const override
  {
    double am = ab::composite_da_multiplier( s );

    if ( affected_by.bestial_wrath.direct )
      am *= 1 + p()->buffs.bestial_wrath->check_value();

    if ( affected_by.master_of_beasts.direct )
      am *= 1 + p()->cache.mastery() * p()->mastery.master_of_beasts->effectN( affected_by.master_of_beasts.direct ).mastery_value();

    if ( affected_by.sniper_training.direct )
      am *= 1 + p()->cache.mastery() * p()->mastery.sniper_training->effectN( affected_by.sniper_training.direct ).mastery_value();

    if ( affected_by.spirit_bond.direct )
    {
      double bonus = p()->cache.mastery() * p()->mastery.spirit_bond->effectN( affected_by.spirit_bond.direct ).mastery_value();
      bonus *= 1 + p()->mastery.spirit_bond_buff->effectN( 1 ).percent();
      am *= 1 + bonus;
    }

    if ( affected_by.mongoose_fury.direct && p()->buffs.mongoose_fury->check() )
      am *= 1 + p()->buffs.mongoose_fury->stack_value();

    if ( affected_by.wallop.direct && p()->buffs.wallop->check() )
      am *= 1 + p()->buffs.wallop->value();

    if ( affected_by.takedown.direct && p()->buffs.takedown->check() )
      am *= 1 + p()->talents.takedown->effectN( affected_by.takedown.direct ).percent();

    if ( affected_by.tip_of_the_spear.direct && p()->buffs.tip_of_the_spear->check() )
      am *= 1 + p()->talents.tip_of_the_spear_buff->effectN( 1 ).percent();

    if ( affected_by.wyverns_cry.direct )
      am *= 1 + p()->buffs.wyverns_cry->check_stack_value();

    return am;
  }

  double composite_ta_multiplier( const action_state_t* s ) const override
  {
    double am = ab::composite_ta_multiplier( s );

    if ( affected_by.bestial_wrath.tick )
      am *= 1 + p()->buffs.bestial_wrath->check_value();

    if ( affected_by.master_of_beasts.tick )
      am *= 1 + p()->cache.mastery() * p()->mastery.master_of_beasts->effectN( affected_by.master_of_beasts.tick ).mastery_value();

    if ( affected_by.sniper_training.tick )
      am *= 1 + p()->cache.mastery() * p()->mastery.sniper_training->effectN( affected_by.sniper_training.tick ).mastery_value();

    if ( affected_by.spirit_bond.tick )
    {
      double bonus = p()->cache.mastery() * p()->mastery.spirit_bond->effectN( affected_by.spirit_bond.tick ).mastery_value();
      bonus *= 1 + p()->mastery.spirit_bond_buff->effectN( 3 ).percent();
      am *= 1 + bonus;
    }

    if ( affected_by.takedown.tick && p()->buffs.takedown->check() )
      am *= 1 + p()->talents.takedown->effectN( affected_by.takedown.tick ).percent();

    if ( affected_by.wyverns_cry.tick )
      am *= 1 + p()->buffs.wyverns_cry->check_stack_value();
    
    if ( affected_by.mongoose_fury.tick && p()->buffs.mongoose_fury->check() )
      am *= 1 + p()->buffs.mongoose_fury->stack_value();

    return am;
  }

  double composite_crit_chance() const override
  {
    double cc = ab::composite_crit_chance();

    if ( affected_by.legacy_aspect_of_the_wild )
      cc += p()->buffs.legacy_aspect_of_the_wild->check_value();

    if ( affected_by.bullseye_crit_chance )
      cc += p()->buffs.bullseye->check_stack_value();

    return cc;
  }

  double composite_crit_damage_bonus_multiplier() const override
  {
    double cm = ab::composite_crit_damage_bonus_multiplier();

    if ( affected_by.trueshot_crit_damage_bonus && p()->buffs.trueshot->check() )
      cm *= 1 + p()->talents.trueshot->effectN( 4 ).percent();

    if ( affected_by.stargazer && p()->buffs.stargazer->check() )
      cm *= 1 + p()->buffs.stargazer->stack_value();

    return cm;
  }

  double composite_target_crit_damage_bonus_multiplier( player_t* target ) const override
  {
    double cm = ab::composite_target_crit_damage_bonus_multiplier( target );

    if ( affected_by.outland_venom )
      cm *= 1 + td( target )->debuffs.outland_venom->check_stack_value();

    return cm;
  }

  double composite_target_da_multiplier( player_t* target ) const override
  {
    double da = ab::composite_target_da_multiplier( target );

    if ( affected_by.unnatural_causes.direct )
    {
      da *= 1 + p()->talents.unnatural_causes->effectN( 1 ).percent();

      if ( target->health_percentage() < p()->talents.unnatural_causes->effectN( 3 ).base_value() )
        da *= 1.0476;
    }

    if ( affected_by.sentinels_mark.direct )
      da *= 1 + td( target )->debuffs.sentinels_mark->check_value();

    return da;
  }

  double composite_target_ta_multiplier( player_t* target ) const override
  {
    double ta = ab::composite_target_ta_multiplier( target );

    if ( affected_by.unnatural_causes.tick )
    {
      ta *= 1 + p()->talents.unnatural_causes->effectN( 1 ).percent();

      if ( target->health_percentage() < p()->talents.unnatural_causes->effectN( 3 ).base_value() )
        ta *= 1.0476;
    }

    return ta;
  }

  void tick( dot_t* dot ) override
  {
    ab::tick( dot );

    // 2026-04-03: Dire Beast seems to start it's internal cooldown on any bleed tick if the ICD isn't already running regardless of proc or not.
    if ( p()->cooldowns.dire_beast->up() && dire_beast_chance > 0 )
    {
      p()->cooldowns.dire_beast->start();
      if ( p()->rng().roll( dire_beast_chance ) )
      {
        p()->spawn_dire_beast( p()->talents.dire_beast_summon->duration() );
      }
    }
  }

  void update_ready( timespan_t cd ) override
  {
    if ( cd_waste )
      cd_waste -> update_ready( this, cd );

    ab::update_ready( cd );
  }

  virtual double energize_cast_regen( const action_state_t* s ) const
  {
    const int num_targets = this -> n_targets();
    size_t targets_hit = 1;
    if ( ab::energize_type == action_energize::PER_HIT && ( num_targets == -1 || num_targets > 0 ) )
    {
      size_t tl_size = this -> target_list().size();
      targets_hit = ( num_targets < 0 ) ? tl_size : std::min( tl_size, as<size_t>( num_targets ) );
    }
    return targets_hit * this -> composite_energize_amount( s );
  }

  virtual double cast_regen( const action_state_t* s ) const
  {
    const timespan_t execute_time = this -> execute_time();
    const timespan_t cast_time = std::max( execute_time, this -> gcd() );
    const double regen = p() -> resource_regen_per_second( RESOURCE_FOCUS );

    double total_regen = regen * cast_time.total_seconds();
    double total_energize = energize_cast_regen( s );

    return total_regen + floor( total_energize );
  }

  // action list expressions
  std::unique_ptr<expr_t> create_expression( util::string_view name ) override
  {
    if ( util::str_compare_ci( name, "cast_regen" ) )
    {
      // Return the focus that will be regenerated during the cast time or GCD of the target action.
      return make_fn_expr( "cast_regen",
        [ this, state = std::unique_ptr<action_state_t>( this -> get_state() ) ] {
          this -> snapshot_state( state.get(), result_amount_type::NONE );
          state -> target = this -> target;
          return this -> cast_regen( state.get() );
        } );
    }

    // fudge wildfire bomb dot name
    auto splits = util::string_split<util::string_view>( name, "." );
    if ( splits.size() == 3 && splits[ 0 ] == "dot" && splits[ 1 ] == "wildfire_bomb" )
      return ab::create_expression( fmt::format( "dot.wildfire_bomb_dot.{}", splits[ 2 ] ) );

    return ab::create_expression( name );
  }

  void add_pet_stats( pet_t* pet, std::initializer_list<util::string_view> names )
  {
    if ( ! pet )
      return;

    for ( const auto& n : names )
    {
      stats_t* s = pet -> find_stats( n );
      if ( s )
        ab::stats -> add_child( s );
    }
  }

  bool trigger_buff( buff_t *const buff, timespan_t precast_time, timespan_t duration = timespan_t::min() ) const
  {
    const bool in_combat = ab::player -> in_combat;
    const bool triggered = buff -> trigger(duration);
    if ( triggered && ab::is_precombat && !in_combat && precast_time > 0_ms )
    {
      buff -> extend_duration( -std::min( precast_time, buff -> buff_duration() ) );
      buff -> cooldown -> adjust( -precast_time );
    }
    return triggered;
  }

  void adjust_precast_cooldown( timespan_t precast_time ) const
  {
    const bool in_combat = ab::player -> in_combat;
    if ( ab::is_precombat && !in_combat && precast_time > 0_ms )
      ab::cooldown -> adjust( -precast_time );
  }

  player_t* get_random_valid_target( std::optional<int> aoe_override = std::nullopt ) const
  {
    const int aoe = aoe_override.value_or( ab::aoe );

    switch ( aoe )
    {
      case 0: 
        return ab::target;

      case -1:
      {
        const auto tl = ab::target_list();
        if ( !tl.empty() )
          return p()->rng().range( tl );

        break;
      }

      // Capped targets
      default:
      {
        const auto tl = ab::target_list();
        if ( !tl.empty() && aoe > 0 )
        {
          const size_t cap = std::min<size_t>( aoe, tl.size() );
          const size_t t   = p()->rng().template range<size_t>( 0, cap );
          return tl[ t ];
        }
        break;
      }
    }
    return ab::target;
  }

  // BracketSim legacy (12 Nov 2026): Eagletalon's True Focus (7011) - "Trueshot ... reduces the Focus cost of all of
  // your abilities by 25%" (336851 effect 1). The buff ran for the whole Trueshot and nothing read it.
  double cost_pct_multiplier() const override
  {
    double c = ab::cost_pct_multiplier();

    if ( ab::current_resource() == RESOURCE_FOCUS && p()->buffs.legacy_eagletalons_true_focus &&
         p()->buffs.legacy_eagletalons_true_focus->check() )
      c *= 1.0 + p()->buffs.legacy_eagletalons_true_focus->data().effectN( 1 ).percent();

    return c;
  }
};

struct hunter_spell_t : public hunter_action_t<spell_t>
{
  hunter_spell_t( util::string_view n, hunter_t* p, const spell_data_t* s = spell_data_t::nil() ) : hunter_action_t( n, p, s ) {}
  bool usable_moving() const override { return true; }
};

struct hunter_ranged_attack_t : public hunter_action_t<ranged_attack_t>
{
  hunter_ranged_attack_t( util::string_view n, hunter_t* p, const spell_data_t* s = spell_data_t::nil() ) : hunter_action_t( n, p, s ) {}
  bool usable_moving() const override { return true; }
};

struct hunter_melee_attack_t : public hunter_action_t<melee_attack_t>
{
  hunter_melee_attack_t( util::string_view n, hunter_t* p, const spell_data_t* s = spell_data_t::nil() ) : hunter_action_t( n, p, s ) {}

  void init() override
  {
    hunter_action_t::init();

    if ( weapon )
    {
      const weapon_e group = weapon->group();
      if ( group != WEAPON_2H && group != WEAPON_1H && group != WEAPON_SMALL )
        background = true;
    }
  }
};

namespace pets
{
// ==========================================================================
// Hunter Pet
// ==========================================================================

struct hunter_pet_t: public pet_t
{
  struct buffs_t
  {
    buff_t* beast_cleave = nullptr;
  } buffs;

  struct actions_t
  {
    action_t* beast_cleave = nullptr;
  } actions;

  hunter_pet_t( hunter_t* owner, util::string_view pet_name, pet_e pt = PET_HUNTER, bool guardian = false, bool dynamic = false ) :
    pet_t( owner -> sim, owner, pet_name, pt, guardian, dynamic )
  {
    owner_coeff.ap_from_ap = 0.15;

    main_hand_weapon.type       = WEAPON_BEAST;
    main_hand_weapon.swing_time = 2_s;
  }

  void schedule_ready( timespan_t delta_time, bool waiting ) override
  {
    if ( main_hand_attack && !main_hand_attack->execute_event )
      main_hand_attack->schedule_execute();

    pet_t::schedule_ready( delta_time, waiting );
  }

  double composite_melee_attack_power() const override
  {
    double ap = pet_t::composite_melee_attack_power();

    return ap;
  }

  // BracketSim legacy (4 Oct 2026): Enfeebled Mark (conduit 137) - "Your attacks and abilities deal X% increased damage
  // to enemies inside Resonating Arrow" - the pet's attacks too, as upstream shadowlands applied it to pets.
  double composite_player_target_multiplier( player_t* target, school_e school ) const override
  {
    double m = pet_t::composite_player_target_multiplier( target, school );
    auto o = static_cast<hunter_t*>( owner );
    if ( o->legacy_conduits.has( 137 ) && o->buffs.legacy_resonating_arrow && o->buffs.legacy_resonating_arrow->check() )
      m *= 1.0 + o->legacy_conduits.percent( 137 );
    // BracketSim legacy compatibility: Strength of the Pack (conduit 224) - the pets' damage too.
    if ( o->buffs.legacy_strength_of_the_pack )
      m *= 1.0 + o->buffs.legacy_strength_of_the_pack->check_value();
    return m;
  }

  // BracketSim legacy (27 Sep 2026): Resonating Arrow's crit for the hunter's pets too (308498 effect 2).
  double composite_player_target_crit_chance( player_t* target ) const override
  {
    double crit = pet_t::composite_player_target_crit_chance( target );
    auto o = static_cast<hunter_t*>( owner );
    if ( o->buffs.legacy_resonating_arrow )
      crit += o->buffs.legacy_resonating_arrow->check_value();
    return crit;
  }

  void create_buffs() override
  {
    pet_t::create_buffs();

    buffs.beast_cleave =
      make_buff( this, "beast_cleave", find_spell( 118455 ) )
      -> set_default_value( o()->talents.beast_cleave.ok() ? o() -> talents.beast_cleave -> effectN( 1 ).percent() : 1.0 );
  }

  hunter_t* o()             { return static_cast<hunter_t*>( owner ); }
  const hunter_t* o() const { return static_cast<hunter_t*>( owner ); }

  void init_spells() override;
};

static std::pair<timespan_t, int> dire_beast_duration( hunter_t* p, timespan_t base_duration )
{
  // Dire beast gets a chance for an extra attack based on haste
  // rather than discrete plateaus.  At integer numbers of attacks,
  // the beast actually has a 50% chance of n-1 attacks and 50%
  // chance of n.  It (apparently) scales linearly between n-0.5
  // attacks to n+0.5 attacks.  This uses beast duration to
  // effectively alter the number of attacks as the duration itself
  // isn't important and combat log testing shows some variation in
  // attack speeds.  This is not quite perfect but more accurate
  // than plateaus.
  const timespan_t swing_time       = 2_s * p->cache.auto_attack_speed();
  double partial_attacks_per_summon = base_duration / swing_time;
  int base_attacks_per_summon       = static_cast<int>( partial_attacks_per_summon );
  partial_attacks_per_summon -= static_cast<double>( base_attacks_per_summon );

  if ( p->rng().roll( partial_attacks_per_summon ) )
    base_attacks_per_summon += 1;

  return { base_attacks_per_summon * swing_time, base_attacks_per_summon };
}

// ==========================================================================
// Dark Minion (Corpsecaller)
// ==========================================================================

struct dark_minion_t final : public hunter_pet_t
{
  struct 
  {
    action_t* shoot          = nullptr;
    action_t* blighted_arrow = nullptr;
  } actions;

  dark_minion_t( hunter_t* owner, util::string_view n = "dark_minion" ) 
    : hunter_pet_t( owner, n, PET_HUNTER, true /* GUARDIAN */, true /* dynamic */ )
  {
    resource_regeneration = regen_type::DISABLED;
    owner_coeff.ap_from_ap = 1;
  }

  void update_stats() override
  {
    // 2026-01-25: Dark Minions only seem to inherit AP and Crit from the player.
    current_pet_stats.attack_power_from_ap = owner->composite_total_attack_power_by_type( owner->default_ap_type() ) * owner_coeff.ap_from_ap;
    sim->print_debug( "{} refreshed AP from owner (ap={})", name(), composite_melee_attack_power() );

    current_pet_stats.composite_melee_crit = owner->cache.attack_crit_chance();
    current_pet_stats.composite_spell_crit = owner->cache.spell_crit_chance();
    sim->print_debug( "{} refreshed Critical Strike from owner (crit={})", name(), current_pet_stats.composite_melee_crit, owner->cache.attack_crit_chance() );

    this->adjust_dynamic_cooldowns();
  }

  void init_action_list() override
  {
    pet_t::init_action_list();

    action_priority_list_t* def = get_action_priority_list( "default" );
    def->add_action( "shoot" );
  }

  void summon( timespan_t duration = 0_ms ) override
  {
    hunter_pet_t::summon( duration );

    o()->procs.dark_minion_spawn->occur();
  }

  void arise() override
  {
    pet_t::arise();

    /* 2026-01-25: Dark Minions don't cast Shoot for ~1.25s after they spawn.
                   Further log data required for more accurate range. */
    actions.shoot->cooldown->start( owner->rng().range( 1000_ms, 1500_ms ) );
  }

  void init_spells() override;

  action_t* create_action( util::string_view name, util::string_view options_str ) override;
};

// ==========================================================================
// Dire Critter
// ==========================================================================

struct dire_critter_t : public hunter_pet_t
{
  struct buffs_t
  {
    buff_t* bestial_wrath;
    buff_t* pet_damage;
  } buffs;

  struct actions_t
  {
    action_t* kill_command = nullptr;
  } actions;

  dire_critter_t( hunter_t* owner, util::string_view n = "dire_beast" )
    : hunter_pet_t( owner, n, PET_HUNTER, true /* GUARDIAN */, true /* dynamic */ )
  {
    resource_regeneration = regen_type::DISABLED;
  }

  // Used to trigger any behaviour that needs to run after base summon() but before auto attacks start...
  // for inheriting child classes.
  virtual void additional_summon_behavior() {};

  void create_buffs() override
  {
    hunter_pet_t::create_buffs();

    buffs.bestial_wrath =
      make_buff( this, "bestial_wrath", o()->talents.wildspeaker_bestial_wrath )
        ->set_default_value( o()->talents.wildspeaker_bestial_wrath->effectN( 1 ).percent() );

    buffs.pet_damage = 
      make_buff( this, "pet_damage", o()->specs.pet_damage )
        ->set_default_value_from_effect_type( A_MOD_DAMAGE_PERCENT_DONE );
  }

  void summon( timespan_t duration = 0_ms ) override
  {
    hunter_pet_t::summon( duration );

    if ( o()->talents.dire_cleave.ok() )
      hunter_pet_t::buffs.beast_cleave->trigger( o()->talents.dire_cleave->effectN( 2 ).time_value() );

    if ( o()->talents.wildspeaker.ok() && o()->buffs.bestial_wrath->check() )
      buffs.bestial_wrath->trigger( o()->buffs.bestial_wrath->remains() );

    buffs.pet_damage->trigger();
    
    additional_summon_behavior();

    if ( main_hand_attack )
      main_hand_attack->execute();
  }

  double composite_player_multiplier( school_e school ) const override
  {
    double m = hunter_pet_t::composite_player_multiplier( school );

    if ( o()->talents.dire_frenzy.ok() )
      m *= 1 + o()->talents.dire_frenzy->effectN( 2 ).percent();

    if ( buffs.pet_damage->check() )
      m *= 1 + buffs.pet_damage->check_value();

    if ( buffs.bestial_wrath->has_common_school( school ) )
      m *= 1 + buffs.bestial_wrath->check_value();

    return m;
  }

  void init_spells() override;
};

// ==========================================================================
// Dark Hound (Corpsecaller)
// ==========================================================================

struct dark_hound_t final : public dire_critter_t
{
  struct
  {
    action_t* shadow_thrash = nullptr;
  } actions;

  dark_hound_t( hunter_t* owner, util::string_view n = "dark_hound" ) : dire_critter_t( owner, n )
  {
    resource_regeneration  = regen_type::DISABLED;
    owner_coeff.ap_from_ap = 1.5;
    auto_attack_multiplier = 4;
  }

  void summon( timespan_t duration = 0_ms ) override
  {
    dire_critter_t::summon( duration );

    o()->procs.dark_hound_spawn->occur();
  }

  void init_spells() override;
};

// ==========================================================================
// Dire Beast
// ==========================================================================

struct dire_beast_t final : public dire_critter_t
{
  dire_beast_t( hunter_t* owner, util::string_view n = "dire_beast" ) : dire_critter_t( owner, n )
  {
    // 11-10-22 Dire Beast - Damage increased by 400%. (15% -> 60%)
    // 13-10-22 Dire Beast damage increased by 50%. (60% -> 90%)
    // 22-7-24 Dire Beast damage increased by 10% (90% -> 100%)
    owner_coeff.ap_from_ap = 1;
  }

  void summon( timespan_t duration = 0_ms ) override
  {
    dire_critter_t::summon( duration );

    o()->procs.dire_beast_spawn->occur();
  }
};

// =========================================================================
// Fenryr
// =========================================================================

struct fenryr_td_t final : public actor_target_data_t
{
public:
  struct dots_t
  {
    dot_t* ravenous_leap = nullptr;
  } dots;

  fenryr_td_t( player_t* target, fenryr_t* p );
};

struct fenryr_t final : public dire_critter_t
{
  struct actions_t
  {
    action_t* ravenous_leap = nullptr;
  } actions;

  target_specific_t<fenryr_td_t> target_data;

  fenryr_t( hunter_t* owner, util::string_view n = "fenryr" ) : dire_critter_t( owner, n )
  {
    // 9-7-25 Hati and Fenryr base damage increased to about 2x of a normal Dire Beast's damage.
    owner_coeff.ap_from_ap = 2;
  }

  void summon( timespan_t duration = 0_ms ) override
  {
    dire_critter_t::summon( duration );

    actions.ravenous_leap->execute_on_target( target );
  }

  const fenryr_td_t* find_target_data( const player_t* target ) const override
  {
    return target_data[ target ];
  }

  fenryr_td_t* get_target_data( player_t* target ) const override
  {
    fenryr_td_t*& td = target_data[target];
    if ( !td )
      td = new fenryr_td_t( target, const_cast<fenryr_t*>( this ) );
    return td;
  }

  void init_spells() override;
};

// ==========================================================================
// Hati
// ==========================================================================

struct hati_t final : public dire_critter_t
{
  hati_t( hunter_t* owner, util::string_view n = "hati" ) : dire_critter_t( owner, n )
  {
   // 9-7-25 Hati and Fenryr base damage increased to about 2x of a normal Dire Beast's damage.
    owner_coeff.ap_from_ap = 2;
  }
};

// ==========================================================================
// Bear
// ==========================================================================

struct bear_td_t final : public actor_target_data_t
{
public:
  struct dots_t
  {
    dot_t* rend_flesh = nullptr;
  } dots;

  bear_td_t( player_t* target, bear_t* p );
};

struct bear_t final : public dire_critter_t
{
  struct buffs_t
  {
    buff_t* bear_summon;
  } buffs;

  struct actions_t
  {
    action_t* rend_flesh = nullptr;
  } actions;
  
  target_specific_t<bear_td_t> target_data;

  bear_t( hunter_t* owner, util::string_view n = "bear" ) : dire_critter_t( owner, n )
  {
    owner_coeff.ap_from_ap = 0.6;
    auto_attack_multiplier = 7;
    main_hand_weapon.swing_time = 1.5_s;
  }

  void additional_summon_behavior() override
  {
    buffs.bear_summon->trigger();

    o()->trigger_huntmasters_call();
  }

  void summon( timespan_t duration = 0_ms ) override
  {
    dire_critter_t::summon( duration );

    if ( actions.rend_flesh )
      actions.rend_flesh->execute_on_target( target );
  }

  double composite_player_multiplier( school_e school ) const override
  {
    double m = dire_critter_t::composite_player_multiplier( school );

    if ( buffs.bear_summon->has_common_school( school ) )
      m *= 1 + buffs.bear_summon->check_value();
    
    return m;
  }

  void create_buffs() override
  {
    dire_critter_t::create_buffs();

    buffs.bear_summon = make_buff( this, "bear_summon", o()->talents.howl_of_the_pack_leader_bear_buff )
      ->set_default_value_from_effect( 1 );
  }

  const bear_td_t* find_target_data( const player_t* target ) const override
  {
    return target_data[ target ];
  }

  bear_td_t* get_target_data( player_t* target ) const override
  {
    bear_td_t*& td = target_data[target];
    if ( !td )
      td = new bear_td_t( target, const_cast<bear_t*>( this ) );
    return td;
  }

  void init_spells() override;
};

// Base class for pets from player stable
// TODO move code to hunter_main_pet_base_t and remove
struct stable_pet_t : public hunter_pet_t
{
  struct actions_t
  {
    action_t* stomp = nullptr;
    action_t* stomp_2pc = nullptr;
    action_t* thundering_hooves = nullptr;
  } actions;

  stable_pet_t( hunter_t* owner, util::string_view pet_name, pet_e pet_type ):
    hunter_pet_t( owner, pet_name, pet_type, false /* GUARDIAN */, true /* dynamic */ )
  {
    stamina_per_owner = 0.7;
    owner_coeff.ap_from_ap = 0.6;

    initial.armor_multiplier *= 1.05;

    main_hand_weapon.swing_time = owner -> options.pet_attack_speed;
  }
  
  void init_spells() override;
};

// ==========================================================================
// Main Pet base
// ==========================================================================

struct hunter_main_pet_base_td_t: public actor_target_data_t
{
public:
  struct dots_t
  {
    dot_t* bloodshed = nullptr;
    dot_t* sic_em = nullptr;
  } dots;

  hunter_main_pet_base_td_t( player_t* target, hunter_main_pet_base_t* p );
};

struct hunter_main_pet_base_t : public stable_pet_t
{
  struct dots_t
  {
    dot_t* bloodshed = nullptr;
  } dots;

  struct actions_t
  {
    action_t* kill_command = nullptr;
    action_t* kill_cleave = nullptr;
    action_t* bestial_wrath = nullptr;
    action_t* bloodshed = nullptr;
    action_t* wild_thrash = nullptr;
    action_t* void_nova = nullptr;
  } actions;

  struct buffs_t
  {
    buff_t* bestial_wrath = nullptr;
  } buffs;

  target_specific_t<hunter_main_pet_base_td_t> target_data;

  hunter_main_pet_base_t( hunter_t* owner, util::string_view pet_name, pet_e pet_type ) : stable_pet_t( owner, pet_name, pet_type ) {}

  void create_buffs() override
  {
    stable_pet_t::create_buffs();

    // BracketSim legacy compatibility: One With the Beast raises the main pet's
    // Bestial Wrath, which is where Shadowlands applied it.
    buffs.bestial_wrath =
      make_buff( this, "bestial_wrath", find_spell( 186254 ) )
        -> set_default_value( find_spell( 186254 ) -> effectN( 1 ).percent() +
                              o() -> legacy_conduits.percent( 185 ) )
        -> set_cooldown( 0_ms );
  }

  double composite_melee_auto_attack_speed() const override
  {
    double as = stable_pet_t::composite_melee_auto_attack_speed();

    if ( o()->talents.frenzy.ok() )
      as /= 1 + o()->talents.frenzy->effectN( 1 ).percent();

    return as;
  }

  double composite_player_multiplier( school_e school ) const override
  {
    double m = stable_pet_t::composite_player_multiplier( school );

    if ( buffs.bestial_wrath -> has_common_school( school ) )
      m *= 1 + buffs.bestial_wrath -> check_value();

    return m;
  }

  // BracketSim legacy compatibility (12 Nov 2026): Rylakstalker's Piercing Fangs (7010, 336845 effect 1: Modify Crit
  // Damage Done%). "While Bestial Wrath is active, your pet's critical damage dealt is increased by 35%" - the whole
  // critical hit, as Shadowlands 9.2.7 did (hunter_main_pet_base_t::composite_player_critical_damage_multiplier, keyed
  // to the pet's own Bestial Wrath). It used to multiply only the crit BONUS on pet actions, about half the effect.
  double composite_player_critical_damage_multiplier( const action_state_t* s, school_e school ) const override
  {
    double m = stable_pet_t::composite_player_critical_damage_multiplier( s, school );

    if ( o()->shadowlands_legacy.rylakstalkers_piercing_fangs && buffs.bestial_wrath->check() )
      m *= 1 + o()->find_spell( 336845 )->effectN( 1 ).percent();

    return m;
  }

  const hunter_main_pet_base_td_t* find_target_data( const player_t* target ) const override
  {
    return target_data[ target ];
  }

  hunter_main_pet_base_td_t* get_target_data( player_t* target ) const override
  {
    hunter_main_pet_base_td_t*& td = target_data[target];
    if ( !td )
      td = new hunter_main_pet_base_td_t( target, const_cast<hunter_main_pet_base_t*>( this ) );
    return td;
  }

  void moving() override { return; }

  void init_spells() override;
  void init_special_effects() override;
};

// ==========================================================================
// Animal Companion
// ==========================================================================

struct animal_companion_t final : public hunter_main_pet_base_t
{
  animal_companion_t( hunter_t* owner ) : hunter_main_pet_base_t( owner, "animal_companion", PET_HUNTER )
  {
    resource_regeneration = regen_type::DISABLED;
  }

  void init_spells() override;
};

// ==========================================================================
// Nature's Ally Pet
// ==========================================================================

struct natures_ally_pet_t final : public hunter_main_pet_base_t
{
  natures_ally_pet_t( hunter_t* owner ) : hunter_main_pet_base_t( owner, "natures_ally_pet", PET_HUNTER )
  {
    resource_regeneration = regen_type::DISABLED;
  }

  void create_buffs() override
  {
    hunter_main_pet_base_t::create_buffs();

    // Nature's Ally pets have a unique Bestial Wrath aura
    buffs.bestial_wrath =
      make_buff( this, "bestial_wrath_apex", find_spell( 1285912 ) )
        ->set_default_value_from_effect_type( A_MOD_DAMAGE_PERCENT_DONE )
        ->set_cooldown( 0_ms );
  }

  void summon( timespan_t duration = 0_ms ) override
  {
    hunter_main_pet_base_t::summon( duration );

    if ( main_hand_attack )
      main_hand_attack->execute();
  }
};

// ==========================================================================
// Main Pet
// ==========================================================================

struct hunter_main_pet_td_t: public hunter_main_pet_base_td_t
{
public:
  hunter_main_pet_td_t( player_t* target, hunter_main_pet_t* p );
};

struct hunter_main_pet_t final : public hunter_main_pet_base_t
{
  struct actions_t
  {
    action_t* basic_attack = nullptr;
    action_t* brutal_companion_ba = nullptr;

    action_t* sic_em              = nullptr;
    action_t* strike_as_one       = nullptr;
    action_t* strike_as_one_swipe = nullptr;
    action_t* takedown            = nullptr;

  } actions;

  struct buffs_t
  {
    buff_t* solitary_companion = nullptr;

    buff_t* bloodseeker = nullptr;
  } buffs;
  
  target_specific_t<hunter_main_pet_td_t> target_data;

  hunter_main_pet_t( hunter_t* owner, util::string_view pet_name, pet_e pt ) : hunter_main_pet_base_t( owner, pet_name, pt )
  {
    // FIXME work around assert in pet specs
    // Set default specs
    _spec = default_spec();
  }

  specialization_e default_spec()
  {
    if ( pet_type > PET_NONE          && pet_type < PET_FEROCITY_TYPE ) return PET_FEROCITY;
    if ( pet_type > PET_FEROCITY_TYPE && pet_type < PET_TENACITY_TYPE ) return PET_TENACITY;
    if ( pet_type > PET_TENACITY_TYPE && pet_type < PET_CUNNING_TYPE ) return PET_CUNNING;
    return PET_FEROCITY;
  }

  buff_t* spec_passive() const
  {
    switch ( specialization() )
    {
      case PET_CUNNING:  return o() -> buffs.pathfinding;
      case PET_FEROCITY: return o() -> buffs.predators_thirst;
      case PET_TENACITY: return o() -> buffs.endurance_training;
      default: assert( false && "Invalid pet spec" );
    }
    return nullptr;
  }

  void init_base_stats() override
  {
    hunter_main_pet_base_t::init_base_stats();

    resources.base[RESOURCE_HEALTH] = 6373;
    resources.base[RESOURCE_FOCUS] = 100;

    base_gcd = 1.5_s;

    resources.infinite_resource[RESOURCE_FOCUS] = o() -> resources.infinite_resource[RESOURCE_FOCUS];
  }

  void create_buffs() override
  {
    hunter_main_pet_base_t::create_buffs();

    buffs.bloodseeker =
      make_buff( this, "bloodseeker", o() -> find_spell( 260249 ) )
        -> set_default_value_from_effect( 1 )
        -> add_invalidate( CACHE_AUTO_ATTACK_SPEED );

    buffs.solitary_companion = 
      make_buff( this, "solitary_companion", find_spell( 474751 ) )
      ->set_default_value_from_effect( 2 );
  }

  void init_action_list() override
  {
    if ( action_list_str.empty() )
    {
      action_list_str += "/snapshot_stats";
      action_list_str += "/claw";
      use_default_action_list = true;
    }

    hunter_main_pet_base_t::init_action_list();
  }

  double resource_regen_per_second( resource_e r ) const override
  {
    if ( r == RESOURCE_FOCUS )
      return owner -> resource_regen_per_second( RESOURCE_FOCUS ) * 1.25;

    return hunter_main_pet_base_t::resource_regen_per_second( r );
  }

  void summon( timespan_t duration = 0_ms ) override
  {
    hunter_main_pet_base_t::summon( duration );

    o() -> pets.main = this;
    
    if ( o()->talents.solitary_companion.ok() )
    {
       o()->pets.main->buffs.solitary_companion->trigger();
    }

    if ( o() -> pets.animal_companion )
    {
      o() -> pets.animal_companion -> summon();
      o() -> pets.animal_companion -> schedule_ready(0_s, false);
    }

    spec_passive() -> trigger();
  }

  void demise() override
  {
    hunter_main_pet_base_t::demise();

    if ( o() -> pets.main == this )
    {
      o() -> pets.main = nullptr;

      spec_passive() -> expire();
    }
    if ( o() -> pets.animal_companion )
      o() -> pets.animal_companion -> demise();
  }

  double composite_player_multiplier( school_e school ) const override
  {
    double m = hunter_main_pet_base_t::composite_player_multiplier( school );

    if ( o()->talents.solitary_companion.ok() && buffs.solitary_companion->up() )
      m *= 1 + buffs.solitary_companion->check_value();

    // BracketSim legacy: Coordinated Assault (360952) - the pet's damage +20% too.
    if ( o()->buffs.legacy_coordinated_assault && o()->buffs.legacy_coordinated_assault->check() )
      m *= 1 + o()->find_spell( 360952 )->effectN( 4 ).percent();
    
    return m;
  }

  double composite_melee_auto_attack_speed() const override
  {
    double ah = hunter_main_pet_base_t::composite_melee_auto_attack_speed();

    if ( buffs.bloodseeker && buffs.bloodseeker->check() )
      ah /= 1 + buffs.bloodseeker->check_stack_value();

    return ah;
  }

  const hunter_main_pet_td_t* find_target_data( const player_t* target ) const override
  {
    return target_data[ target ];
  }

  hunter_main_pet_td_t* get_target_data( player_t* target ) const override
  {
    hunter_main_pet_td_t*& td = target_data[target];
    if ( !td )
      td = new hunter_main_pet_td_t( target, const_cast<hunter_main_pet_t*>( this ) );
    return td;
  }

  resource_e primary_resource() const override
  { return RESOURCE_FOCUS; }

  timespan_t available() const override
  {
    // XXX: this will have to be changed if we ever add other foreground attacks to pets besides Basic Attacks
    if ( !actions.basic_attack )
      return hunter_main_pet_base_t::available();

    const auto time_to_fc = timespan_t::from_seconds( ( actions.basic_attack->base_cost() - resources.current[ RESOURCE_FOCUS ] ) /
                                                        resource_regen_per_second( RESOURCE_FOCUS ) );
    const auto time_to_cd = actions.basic_attack->cooldown->remains();
    const auto remains = std::max( time_to_cd, time_to_fc );
    const auto delay_mean = o() -> options.pet_basic_attack_delay;
    const auto delay_stddev = 100_ms;
    const auto lag = rng().gauss( delay_mean, delay_stddev );
    return std::max( remains + lag, 100_ms );
  }

  action_t* create_action( util::string_view name, util::string_view options_str ) override;
  void init_spells() override;
};

namespace actions
{

static void trigger_beast_cleave( const action_state_t* s, const double multiplier )
{
  if ( !s->action->result_is_hit( s->result ) )
    return;

  if ( s->action->sim->active_enemies < 2 )
    return;

  if ( multiplier <= 0.0 )
    return;

  auto p = debug_cast<hunter_pet_t*>( s->action->player );

  if ( !p->buffs.beast_cleave->up() )
    return;

  // 2026-08-14: Crit bonuses are not Beast Cleaved across the board.
  auto amount = s->result_total;
  if ( p->o()->bugs && s->result == RESULT_CRIT && s->result_crit_bonus > 0 )
  {
    amount /= ( 1.0 + s->result_crit_bonus ) / 2.0;
  }
  
  // Target multipliers do not replicate to secondary targets
  amount *= multiplier;
  amount *= ( 1.0 / s->target_da_multiplier );
  amount *= ( 1.0 / s->target_pet_multiplier );

  p->actions.beast_cleave->execute_on_target( s->target, amount );
}

// Template for common hunter pet action code.
template <class T_PET, class Base>
struct hunter_pet_action_t : public Base
{
private:
  using ab = Base;
public:

  double dire_beast_chance = 0;

  struct {
    // Hunter
    damage_affected_by unnatural_causes;

    // Beast Mastery
    damage_affected_by bestial_wrath;
    damage_affected_by master_of_beasts;

    // Survival
    damage_affected_by spirit_bond;
    damage_affected_by tip_of_the_spear;
    damage_affected_by mongoose_fury;

    // Pack Leader
    damage_affected_by wyverns_cry;

    // Sentinel
    bool stargazer = false;
  } affected_by;

  hunter_pet_action_t( util::string_view n, T_PET* p, const spell_data_t* s = spell_data_t::nil() ) :
    ab( n, p, s )
  {
    // If pets are not reported separately, create single stats_t objects for the various pet abilities.
    if ( ! ab::sim -> report_pets_separately )
    {
      auto first_pet = p -> owner -> find_pet( p -> name_str );
      if ( first_pet != nullptr && first_pet != p )
      {
        auto it = range::find( p -> stats_list, ab::stats );
        if ( it != p -> stats_list.end() )
        {
          p -> stats_list.erase( it );
          delete ab::stats;
          ab::stats = first_pet -> get_stats( ab::name_str, this );
        }
      }
    }

    affected_by.unnatural_causes = parse_damage_affecting_aura( this, o()->talents.unnatural_causes_debuff );

    affected_by.bestial_wrath = parse_damage_affecting_aura( this, o()->talents.bestial_wrath );
    affected_by.master_of_beasts = parse_damage_affecting_aura( this, o()->mastery.master_of_beasts );

    affected_by.spirit_bond = parse_damage_affecting_aura( this, o()->mastery.spirit_bond );
    affected_by.tip_of_the_spear = parse_damage_affecting_aura( this, o()->talents.tip_of_the_spear_buff );
    affected_by.mongoose_fury = parse_damage_affecting_aura( this, o()->talents.mongoose_fury_buff );

    affected_by.wyverns_cry = parse_damage_affecting_aura( this, o()->talents.howl_of_the_pack_leader_wyvern_buff );

    affected_by.stargazer = check_affected_by( this, o()->talents.stargazer_buff->effectN( 1 ) );
  }
  
  void init() override
  {
    ab::init();

    if ( o()->talents.dire_beast.ok() )
    {
      if ( dire_beast_chance == 0 )
      {
        for ( size_t i = 1; i <= ab::data().effect_count(); i++ )
        {
          if ( ab::data().effectN( i ).subtype() == effect_subtype_t::A_PERIODIC_DAMAGE &&
            ab::data().get_school_type() == SCHOOL_PHYSICAL &&
            ( ab::data().effectN( i ).mechanic() == MECHANIC_BLEED || ab::data().mechanic() == MECHANIC_BLEED ) )
          {
            dire_beast_chance = o()->talents.dire_beast->effectN( 1 ).percent();
            break;
          }
        }
      }
    }

    if ( dire_beast_chance > 0 )
      ab::sim->print_debug( "{} action {} set to trigger Dire Beast with {}% chance", ab::player->name(), ab::name(), dire_beast_chance * 100 );
  }

  double composite_da_multiplier( const action_state_t* s ) const override
  {
    double am = ab::composite_da_multiplier( s );

    if ( affected_by.bestial_wrath.direct )
      am *= 1 + o()->buffs.bestial_wrath->check_value();

    if ( affected_by.master_of_beasts.direct )
      am *= 1 + o()->cache.mastery() * o()->mastery.master_of_beasts->effectN( affected_by.master_of_beasts.direct ).mastery_value();

    if ( affected_by.spirit_bond.direct )
    {
      double bonus = o()->cache.mastery() * o()->mastery.spirit_bond->effectN( affected_by.spirit_bond.direct ).mastery_value();
      bonus *= 1 + o()->mastery.spirit_bond_buff->effectN( 1 ).percent();
      am *= 1 + bonus;
    }

    if ( affected_by.mongoose_fury.direct && o()->buffs.mongoose_fury->check() )
    {
      am *= 1 + o()->buffs.mongoose_fury->check_stack_value();
    }

    if ( affected_by.tip_of_the_spear.direct && o()->buffs.tip_of_the_spear->check() )
      am *= 1 + o()->talents.tip_of_the_spear_buff->effectN( 1 ).percent();

    if ( affected_by.wyverns_cry.direct )
      am *= 1 + o()->buffs.wyverns_cry->check_stack_value();

    return am;
  }

  double composite_ta_multiplier( const action_state_t* s ) const override
  {
    double am = ab::composite_ta_multiplier( s );

    if ( affected_by.bestial_wrath.tick )
      am *= 1 + o()->buffs.bestial_wrath->check_value();

    if ( affected_by.master_of_beasts.tick )
      am *= 1 + o()->cache.mastery() * o()->mastery.master_of_beasts->effectN( affected_by.master_of_beasts.tick ).mastery_value();

    if ( affected_by.spirit_bond.tick )
    {
      double bonus = o()->cache.mastery() * o()->mastery.spirit_bond->effectN( affected_by.spirit_bond.tick ).mastery_value();
      bonus *= 1 + o()->mastery.spirit_bond_buff->effectN( 3 ).percent();
      am *= 1 + bonus;
    }

    if ( affected_by.wyverns_cry.tick )
      am *= 1 + o()->buffs.wyverns_cry->check_stack_value();

    return am;
  }

  double composite_crit_chance() const override
  {
    // Aspect of the Wild granted the same 10 percentage-point critical strike
    // bonus to the Hunter's pet. Keep it scoped to Hunter pet actions instead
    // of registering a global owner stat buff.
    return ab::composite_crit_chance() + o()->buffs.legacy_aspect_of_the_wild->check_value();
  }

  double composite_crit_damage_bonus_multiplier() const override
  {
    double cm = ab::composite_crit_damage_bonus_multiplier();

    if ( affected_by.stargazer && o()->buffs.stargazer->check() )
      cm *= 1 + o()->buffs.stargazer->stack_value();

    // BracketSim legacy compatibility: Rylakstalker's Piercing Fangs, runeforge
    // 7010, spell 336845. "Your pet's critical damage is increased by 35% while
    // Bestial Wrath is active."
    //
    // DETECTED BUT NEVER READ, which is worse than absent: the flag was set
    // from the bonus id on 7010 and nothing anywhere asked for it, so the
    // legendary equipped, showed its tooltip, and did nothing. Same shape as
    // the trinket effect-worth table that sat unread for a day.
    //
    // 12 Nov 2026: moved to hunter_main_pet_base_t::composite_player_critical_damage_multiplier - here it scaled only
    // the crit bonus (2.35x crits instead of 2.7x).

    return cm;
  }

  double composite_target_da_multiplier( player_t* target ) const override
  {
    double da = ab::composite_target_da_multiplier( target );

    if ( affected_by.unnatural_causes.direct )
    {
      da *= 1 + o()->talents.unnatural_causes->effectN( 1 ).percent();

      if ( target->health_percentage() < o()->talents.unnatural_causes->effectN( 3 ).base_value() )
        da *= 1.0476;
    }

    return da;
  }

  double composite_target_ta_multiplier( player_t* target ) const override
  {
    double ta = ab::composite_target_ta_multiplier( target );

    if ( affected_by.unnatural_causes.tick )
    {
      ta *= 1 + o()->talents.unnatural_causes->effectN( 1 ).percent();

      if ( target->health_percentage() < o()->talents.unnatural_causes->effectN( 3 ).base_value() )
        ta *= 1.0476;
    }

    return ta;
  }

  void tick( dot_t* dot ) override
  {
    ab::tick( dot );

    // 2026-04-03: Dire Beast seems to start it's internal cooldown on any bleed tick if the ICD isn't already running regardless of proc or not.
    if ( o()->cooldowns.dire_beast->up() && dire_beast_chance > 0 )
    {
      o()->cooldowns.dire_beast->start();
      if ( o()->rng().roll( dire_beast_chance ) )
      {
        o()->spawn_dire_beast( o()->talents.dire_beast_summon->duration() );
      }
    }
  }

  T_PET* p() { return static_cast<T_PET*>( ab::player ); }
  const T_PET* p() const { return static_cast<T_PET*>( ab::player ); }

  hunter_t* o() { return p()->o(); }
  const hunter_t* o() const { return p()->o(); }

  bool usable_moving() const override { return true; }
};

template <typename Pet>
struct hunter_pet_attack_t: public hunter_pet_action_t<Pet, melee_attack_t>
{
private:
  using ab = hunter_pet_action_t<Pet, melee_attack_t>;
public:

  hunter_pet_attack_t( util::string_view n, Pet* p, const spell_data_t* s ) : ab( n, p, s ) {}
};

template <typename Pet>
struct hunter_pet_melee_t: public hunter_pet_action_t<Pet, melee_attack_t>
{
private:
  using ab = hunter_pet_action_t<Pet, melee_attack_t>;
public:

  hunter_pet_melee_t( util::string_view n, Pet* p ):
    ab( n, p )
  {
    ab::background = ab::repeating = true;
    ab::special = false;

    ab::weapon = &( p->main_hand_weapon );
    ab::weapon_multiplier = 1;

    ab::base_execute_time = ab::weapon->swing_time;
    ab::school = SCHOOL_PHYSICAL;
    ab::may_crit = true;
  }

  timespan_t execute_time() const override
  {
    // There is a cap of ~.25s for pet auto attacks
    timespan_t t = ab::execute_time();
    if ( t < 0.25_s )
      t = 0.25_s;
    return t;
  }
};

// ==========================================================================
// Hunter Pet Attacks
// ==========================================================================

// Void Nova (Beast Mastery MID3 2pc) ========================================

struct void_nova_t final : hunter_pet_action_t<hunter_main_pet_base_t, spell_t>
{
  using ab = hunter_pet_action_t<hunter_main_pet_base_t, spell_t>;

  void_nova_t( hunter_main_pet_base_t* p )
    : ab( "void_nova", p, p->o()->tier_set.mid_s3_bm_void_nova )
  {
    background = dual = true;
    aoe = data().max_targets();
    radius = data().effectN( 2 ).radius();
  }
};

// Kill Command ============================================================

struct kill_command_bm_t: public hunter_pet_attack_t<hunter_main_pet_base_t>
{
  // Legacy Azerite: Serrated Jaws rolls per cast for extra damage and Focus.
  struct
  {
    double chance = 0.0;
    double energize_amount = 0.0;
    double bonus_da = 0.0;
    gain_t* gain = nullptr;
    bool procced = false;
  } legacy_serrated_jaws;

  kill_command_bm_t( hunter_main_pet_base_t* p, const spell_data_t* s ) : hunter_pet_attack_t( "kill_command", p, s )
  {
    background = dual = proc = true;

    if ( o()->legacy_azerite.serrated_jaws.ok() )
    {
      legacy_serrated_jaws.chance = o()->legacy_azerite.serrated_jaws.spell()->effectN( 3 ).percent();
      legacy_serrated_jaws.energize_amount = o()->legacy_azerite.serrated_jaws.spell()->effectN( 2 ).base_value();
      legacy_serrated_jaws.bonus_da = o()->legacy_azerite.serrated_jaws.value( 1 );
      legacy_serrated_jaws.gain =
          p->resource_regeneration != regen_type::DISABLED ? p->get_gain( "Serrated Jaws (Azerite)" ) : nullptr;
    }
  }

  double bonus_da( const action_state_t* s ) const override
  {
    double b = hunter_pet_attack_t::bonus_da( s );

    if ( legacy_serrated_jaws.procced )
      b += legacy_serrated_jaws.bonus_da;

    // Legacy Azerite: Dire Consequences (effect 1, Beast Mastery), read at hit time.
    b += o()->legacy_azerite.dire_consequences.value( 1 );

    return b;
  }

  void execute() override
  {
    legacy_serrated_jaws.procced = rng().roll( legacy_serrated_jaws.chance );

    hunter_pet_attack_t::execute();

    if ( legacy_serrated_jaws.procced && legacy_serrated_jaws.gain )
    {
      p()->resource_gain( RESOURCE_FOCUS, legacy_serrated_jaws.energize_amount, legacy_serrated_jaws.gain, this );
    }
  }

  void impact( action_state_t* s ) override
  {
    hunter_pet_attack_t::impact( s );

    if ( o()->tier_set.mid_s3_bm_2pc.ok() && o()->buffs.void_claws->up() &&
         s->action->result_is_hit( s->result ) )
      p()->actions.void_nova->execute_on_target( s->target );

    if ( o() -> talents.kill_cleave.ok() && s -> action -> result_is_hit( s -> result ) &&
      s -> action -> sim -> active_enemies > 1 && p() -> hunter_pet_t::buffs.beast_cleave -> up() )
    {
      // Target multipliers do not replicate to secondary targets
      const double target_da_multiplier = ( 1.0 / s->target_da_multiplier );
      const double target_pet_multiplier = ( 1.0 / s->target_pet_multiplier );

      const double amount = s->result_total * o()->talents.kill_cleave->effectN( 1 ).percent() * target_da_multiplier * target_pet_multiplier;
      p()->actions.kill_cleave->execute_on_target( s->target, amount );
    }
  }

  double composite_da_multiplier( const action_state_t* s ) const override
  {
    double da = hunter_pet_attack_t::composite_da_multiplier( s );

    // TODO 16/2/25: Alpha Predator and Pack Mentality are being combined additively before being applied.
    // 2026-01-18:   Still present.
    double bonus = o()->talents.alpha_predator->effectN( 2 ).percent();

    if ( o()->buffs.howl_of_the_pack_leader_wyvern->check()
      || o()->buffs.howl_of_the_pack_leader_boar->check()
      || o()->buffs.howl_of_the_pack_leader_bear->check() )
    {
      bonus += o()->talents.pack_mentality->effectN( 1 ).percent();
    }

    da *= 1 + bonus;

    if ( o()->buffs.natures_ally_3->check() )
      da *= 1 + o()->talents.natures_ally_3_buff->effectN( 1 ).percent();

    if ( o()->tier_set.mid_s3_bm_2pc.ok() && o()->buffs.void_claws->up() )
      da *= 1 + o()->tier_set.mid_s3_bm_void_claws->effectN( 1 ).percent();

    return da;
  }
  
  double composite_crit_damage_bonus_multiplier() const override
  {
    double cm = hunter_pet_attack_t::composite_crit_damage_bonus_multiplier();

    if ( o() -> talents.go_for_the_throat.ok() )
    {
      cm *= 1 + o() -> talents.go_for_the_throat -> effectN( 2 ).percent() * o() -> cache.attack_crit_chance();
    }

    return cm;
  }
};

struct kill_command_sv_t : public hunter_pet_attack_t<hunter_main_pet_t>
{
  kill_command_sv_t( hunter_main_pet_t* p ) : hunter_pet_attack_t( "kill_command", p, p->o()->talents.kill_command_sv_pet )
  {
  }

  // Legacy Azerite: Dire Consequences (effect 2, Survival). Read at hit time, as for Beast Mastery.
  double bonus_da( const action_state_t* s ) const override
  {
    return hunter_pet_attack_t::bonus_da( s ) + o()->legacy_azerite.dire_consequences.value( 2 );
  }

  void impact( action_state_t* s ) override
  {
    hunter_pet_attack_t::impact( s );

    if ( o()->tier_set.mid_s3_sv_4pc.ok() && s->action->result_is_hit( s->result ) &&
         o()->get_target_data( s->target )->dots.twilight_rot->is_ticking() )
      o()->actions.twilight_nova->execute_on_target( s->target );
  }

  double composite_da_multiplier( const action_state_t* s ) const override
  {
    double da = hunter_pet_attack_t::composite_da_multiplier( s );

    if ( o()->buffs.howl_of_the_pack_leader_wyvern->check()
      || o()->buffs.howl_of_the_pack_leader_boar->check()
      || o()->buffs.howl_of_the_pack_leader_bear->check() )
    {
      da *= 1 + o()->talents.pack_mentality->effectN( 1 ).percent();
    }

    return da;
  }
  
  void trigger_dot( action_state_t* s ) override
  {
    hunter_pet_attack_t::trigger_dot( s );

    o() -> trigger_bloodseeker_update();
  }

  void last_tick( dot_t* d ) override
  {
    hunter_pet_attack_t::last_tick( d );

    o() -> trigger_bloodseeker_update();
  }
};

// Wild Thrash ===============================================================

struct wild_thrash_t : public hunter_pet_attack_t<hunter_pet_t>
{
  wild_thrash_t( hunter_main_pet_base_t* p, const spell_data_t* s ) : hunter_pet_attack_t( "wild_thrash", p, s )
  {
    background = dual = proc = true;
    aoe = -1;
    reduced_aoe_targets      = data().effectN( 2 ).base_value();
  }

  double composite_da_multiplier( const action_state_t* s ) const override
  {
    double dm = hunter_pet_attack_t::composite_da_multiplier( s );

    if ( s->n_targets >= o()->talents.wild_thrash_player->effectN( 2 ).base_value() )
      dm *= 1 + o()->talents.wild_thrash_player->effectN( 1 ).percent();

    return dm;
  }
};

// Sic 'Em ===================================================================

struct sic_em_t : public hunter_pet_attack_t<hunter_main_pet_t>
{
  sic_em_t( hunter_main_pet_t* p ) : hunter_pet_attack_t( "sic_em", p, p->o()->talents.sic_em_bleed )
  {
    background = dual = true;

    auto sao = p->find_action( "strike_as_one" );
    if ( sao )
      sao->add_child( this );
  }
};

// Strike as One =============================================================

struct strike_as_one_t : public hunter_pet_attack_t<hunter_main_pet_t>
{
  strike_as_one_t( hunter_main_pet_t* p, double effectiveness = 1.0 ) : hunter_pet_attack_t( "strike_as_one", p, p->o()->talents.strike_as_one_dmg )
  {
    background = dual = true;
    base_dd_multiplier *= effectiveness;
  }

  double composite_da_multiplier( const action_state_t* s ) const override
  {
    double dm = hunter_pet_attack_t::composite_da_multiplier( s );

    if ( s->n_targets > 1 )
      dm *= 1 + ( s->n_targets - 1 ) * o()->talents.two_against_many->effectN( 2 ).percent();

    return dm;
  }

  void impact( action_state_t* s ) override
  {
    hunter_pet_attack_t::impact( s );

    if ( o()->talents.sic_em.ok() && s->result == RESULT_CRIT )
      p()->actions.sic_em->execute_on_target( s->target );
  }
};

// Beast Cleave ==============================================================

struct beast_cleave_attack_t: public hunter_pet_attack_t<hunter_pet_t>
{
  beast_cleave_attack_t( hunter_pet_t* p ) : hunter_pet_attack_t( "beast_cleave", p, p->find_spell( 118459 ) )
  {
    background = true;
    callbacks = proc = false;
    may_miss = may_crit = false;
    // The starting damage includes all the buffs
    base_dd_min = base_dd_max = 0;
    spell_power_mod.direct = attack_power_mod.direct = 0;
    weapon_multiplier = 0;

    aoe = -1;
    reduced_aoe_targets = data().effectN( 2 ).base_value();
    target_filter_callback = secondary_targets_only();
  }

  void init() override
  {
    hunter_pet_attack_t::init();

    snapshot_flags |= STATE_TGT_MUL_DA;
    snapshot_flags |= STATE_TGT_MUL_PET;
  }
};

// Kill Cleave ==============================================================

struct kill_cleave_t: public hunter_pet_attack_t<hunter_pet_t>
{
  kill_cleave_t( hunter_pet_t* p ) : hunter_pet_attack_t( "kill_cleave", p, p->find_spell( 389448 ) )
  {
    background = true;
    callbacks = proc = false;
    may_miss = may_crit = false;
    // The starting damage includes all the buffs
    base_dd_min = base_dd_max = 0;
    spell_power_mod.direct = attack_power_mod.direct = 0;
    weapon_multiplier = 0;

    aoe = -1;
    reduced_aoe_targets = data().effectN( 2 ).base_value();
    target_filter_callback = secondary_targets_only();
  }

  void init() override
  {
    hunter_pet_attack_t::init();

    snapshot_flags |= STATE_TGT_MUL_DA;
    snapshot_flags |= STATE_TGT_MUL_PET;
  }
};

// Melee ================================================================

struct pet_melee_t : public hunter_pet_melee_t<hunter_pet_t>
{
  pet_melee_t( util::string_view n, hunter_pet_t* p ) : hunter_pet_melee_t( n, p ) {}

  void impact( action_state_t* s ) override
  {
    hunter_pet_melee_t::impact( s );

    trigger_beast_cleave( s, p()->buffs.beast_cleave->default_value );
  }
};

struct main_pet_base_melee_t : public hunter_pet_melee_t<hunter_main_pet_base_t>
{
  struct wildfire_imbuement_t : public hunter_pet_attack_t<hunter_main_pet_base_t>
  {
    wildfire_imbuement_t( hunter_main_pet_base_t* p )
      : hunter_pet_attack_t( "wildfire_imbuement", p, p->o()->talents.wildfire_imbuement_dmg )
    {
      background = dual = true;
    }
  };

  wildfire_imbuement_t* wildfire_imbuement = nullptr;

  main_pet_base_melee_t( util::string_view n, hunter_main_pet_base_t* p )
    : hunter_pet_melee_t( n, p )
  {
    if ( o()->talents.wildfire_imbuement.ok() )
    {
      wildfire_imbuement = new wildfire_imbuement_t( p );
      add_child( wildfire_imbuement );
    }
  }

  void execute() override
  {
    hunter_pet_melee_t::execute();

    if ( o()->buffs.wildfire_imbuement->check() )
      wildfire_imbuement->execute_on_target( target );
  }

  void impact( action_state_t* s ) override
  {
    hunter_pet_melee_t::impact( s );

    trigger_beast_cleave( s, p()->hunter_pet_t::buffs.beast_cleave->default_value );

    if ( o()->buffs.wyverns_cry->check() )
      o()->buffs.wyverns_cry->increment( 1, buff_t::DEFAULT_VALUE(), o()->buffs.wyverns_cry->remains() );
  }
};

// Claw/Bite/Smack ======================================================

struct basic_attack_base_t : public hunter_pet_attack_t<hunter_main_pet_t>
{
  basic_attack_base_t( hunter_main_pet_t* p, util::string_view n, util::string_view suffix ) : 
    hunter_pet_attack_t( fmt::format("{}{}", n, suffix), p, p->find_pet_spell( n ) )
  {
    school = SCHOOL_PHYSICAL;
  }

  void impact( action_state_t* s ) override
  {
    hunter_pet_attack_t::impact( s );

    if ( result_is_hit( s -> result ) )
      trigger_beast_cleave( s, p()->hunter_pet_t::buffs.beast_cleave->default_value );
  }
};

struct basic_attack_main_t final : public basic_attack_base_t
{
  struct {
    double cost_pct = 0;
    double multiplier = 1;
    benefit_t* benefit = nullptr;
  } wild_hunt;

  basic_attack_main_t( hunter_main_pet_t* p, util::string_view n, util::string_view options_str ) :
    basic_attack_base_t( p, n, "" )
  {
    parse_options( options_str );

    auto wild_hunt_spell = p -> find_spell( 62762 );
    wild_hunt.cost_pct = 1 + wild_hunt_spell -> effectN( 2 ).percent();
    wild_hunt.multiplier = 1 + wild_hunt_spell -> effectN( 1 ).percent();
    wild_hunt.benefit = p -> get_benefit( "wild_hunt" );

    p->actions.basic_attack = this;

    if ( p->actions.brutal_companion_ba )
      add_child( p->actions.brutal_companion_ba );
  }

  bool use_wild_hunt() const
  {
    return p() -> resources.current[RESOURCE_FOCUS] > 50;
  }

  double action_multiplier() const override
  {
    double am = basic_attack_base_t::action_multiplier();

    const bool used_wild_hunt = use_wild_hunt();
    if ( used_wild_hunt )
      am *= wild_hunt.multiplier;
    wild_hunt.benefit -> update( used_wild_hunt );

    return am;
  }

  double cost_pct_multiplier() const override
  {
    double c = basic_attack_base_t::cost_pct_multiplier();

    if ( use_wild_hunt() )
      c *= wild_hunt.cost_pct;

    return c;
  }
};

struct brutal_companion_ba_t : public basic_attack_base_t
{
  brutal_companion_ba_t( hunter_main_pet_t* p, util::string_view n ) : basic_attack_base_t( p, n, "_brutal_companion" )
  {
    background = proc = true;
    base_multiplier *= 1 + o()->talents.brutal_companion->effectN( 2 ).percent();
  }
};

// Takedown ===============================================================

struct takedown_t : public hunter_pet_attack_t<hunter_main_pet_t>
{
  takedown_t( hunter_main_pet_t* p ) : hunter_pet_attack_t( "takedown", p, p->o()->talents.takedown_pet )
  {
    background = true;

    // 2026-01-17: Takedown's pet damage spell effect has an energize baked in which is not reflected in-game. 
    energize_type = action_energize::NONE;
  }
};

// Stomp ==================================================================

struct stomp_t : public hunter_pet_attack_t<hunter_pet_t>
{
  stomp_t( hunter_pet_t* p, util::string_view n = "stomp", double dd = 1.0 ) 
    : hunter_pet_attack_t( n, p, p->o()->talents.stomp_dmg )
  {
    background = true;
    aoe = -1;
    base_dd_multiplier *= dd;
  };

  void impact( action_state_t* s ) override
  {
    hunter_pet_attack_t::impact( s );

    if ( o()->tier_set.mid_s2_bm_4pc.ok() )
    {
      o()->buffs.cobra_fang->increment();
    }
  }
};

// Bloodshed ===============================================================

struct bloodshed_t : hunter_pet_attack_t<hunter_main_pet_base_t>
{
  bloodshed_t( hunter_main_pet_base_t* p ) : hunter_pet_attack_t( "bloodshed", p, p->o()->talents.bloodshed_dot )
  {
    background = true;

    // 2026-01-31: Bloodshed is affected by Unnatural Causes but this is not reflected in spell data.
    if ( o()->bugs )
      affected_by.unnatural_causes.tick = as<uint8_t>( 2 );
  }

  void init() override
  {
    hunter_pet_attack_t::init();

    // 2026-02-12: Bloodshed is bugged and cannot proc Dire Beasts.
    if ( o()->bugs )
    {
      dire_beast_chance = 0;
      sim->print_debug( "{} action {} updated to trigger Dire Beast with {}% chance", player->name(), name(), dire_beast_chance * 100 );
    }
  }
};

// Bestial Wrath ===========================================================

struct bestial_wrath_t : hunter_pet_attack_t<hunter_main_pet_base_t>
{
  bestial_wrath_t( hunter_main_pet_base_t* p ) : hunter_pet_attack_t( "bestial_wrath", p, p->find_spell( 344572 ) )
  {
    background = true;
  }

  void impact( action_state_t* s ) override
  {
    hunter_pet_attack_t::impact( s );

    trigger_beast_cleave( s, p()->hunter_pet_t::buffs.beast_cleave->default_value );
  }
};

// Kill Command - Wildspeaker ( Dire Beast ) ===============================

struct kill_command_wildspeaker_t: public hunter_pet_attack_t<dire_critter_t>
{
  kill_command_wildspeaker_t( dire_critter_t* p ) : hunter_pet_attack_t( "kill_command", p, p->o()->talents.wildspeaker_kill_command )
  {
    background = dual = proc = true;
  }

  void impact( action_state_t* s ) override
  {
    hunter_pet_attack_t::impact( s );

    if ( o()->talents.kill_cleave.ok() )
    {
      trigger_beast_cleave( s, o()->talents.kill_cleave->effectN( 1 ).percent() );
    }
  }
  
  double composite_crit_damage_bonus_multiplier() const override
  {
    double cm = hunter_pet_attack_t::composite_crit_damage_bonus_multiplier();

    if ( o() -> talents.go_for_the_throat.ok() )
    {
      cm *= 1 + o() -> talents.go_for_the_throat -> effectN( 2 ).percent() * o() -> cache.attack_crit_chance();
    }

    return cm;
  }
};

// Ravenous Leap (Fenryr) ===================================================

struct ravenous_leap_t : public hunter_pet_attack_t<fenryr_t>
{
  ravenous_leap_t( fenryr_t* p ) : hunter_pet_attack_t( "ravenous_leap", p, p->find_spell( 459753 ) )
  {
    background = true;
    dire_beast_chance = -1;
  }
};

// Rend Flesh (Bear) ===================================================

struct rend_flesh_t : public hunter_pet_attack_t<bear_t>
{
  rend_flesh_t( bear_t* p ) : hunter_pet_attack_t( "rend_flesh", p, p->o()->talents.howl_of_the_pack_leader_bear_bleed )
  {
    background = true;
    aoe = as<int>( data().effectN( 2 ).base_value() );
    dire_beast_chance = -1;
  }

  dot_t* get_dot( player_t* t ) override
  {
    if ( !t )
      t = target;
    if ( !t )
      return nullptr;

    return p()->get_target_data( t )->dots.rend_flesh;
  }

  double composite_ta_multiplier( const action_state_t* s ) const override
  {
    double am = hunter_pet_attack_t::composite_ta_multiplier( s );

    // 2026-02-07: Rend Flesh is double-dipping Spirit Bond's modifier.
    if ( o()->mastery.spirit_bond.ok() )
    {
      double bonus = o()->cache.mastery() * o()->mastery.spirit_bond->effectN( affected_by.spirit_bond.tick ).mastery_value();
      bonus *= 1 + o()->mastery.spirit_bond_buff->effectN( 3 ).percent();
      am *= 1 + bonus;
    }

    return am;
  }

  void impact( action_state_t* s ) override
  {
    hunter_pet_attack_t::impact( s );
  }
};

// Shoot (Dark Minion) =============================================================

struct shoot_t final : public hunter_pet_attack_t<dark_minion_t>
{
  shoot_t( dark_minion_t* p ) : hunter_pet_attack_t( "shoot", p, p->find_spell( 1264357 ) ) 
  {
    /* 2026-01-25: The pet stands around for a variable amount of time between casts.
                   Log testing puts it between 350ms and 650ms but longer testing required. */
    cooldown->duration = rng().range( 350_ms, 650_ms );
  }
};

// Blighted Arrow (Dark Minion) ====================================================

struct blighted_arrow_t final : public hunter_pet_attack_t<dark_minion_t>
{
  blighted_arrow_t( dark_minion_t* p ) : hunter_pet_attack_t( "blighted_arrow", p, p->find_spell( 1264364 ) )
  {
    background = true;
    aoe = -1;
  }
};

// Shadow Thrash (Dark Hound) ======================================================

struct shadow_thrash_t final : public hunter_pet_attack_t<dark_hound_t>
{
  shadow_thrash_t( dark_hound_t* p ) : hunter_pet_attack_t( "shadow_thrash", p, p->find_spell( 1264485 ) )
  {
    background = true;
    aoe = data().max_targets();
  }
};

} // end namespace pets::actions

fenryr_td_t::fenryr_td_t( player_t* target, fenryr_t* p ) : actor_target_data_t( target, p ), dots()
{
  dots.ravenous_leap = target->get_dot( "ravenous_leap", p );
};

bear_td_t::bear_td_t( player_t* target, bear_t* p ) : actor_target_data_t( target, p ), dots()
{
  dots.rend_flesh = target->get_dot( "rend_flesh", p );
};

hunter_main_pet_base_td_t::hunter_main_pet_base_td_t( player_t* target, hunter_main_pet_base_t* p ) : actor_target_data_t( target, p ), dots()
{
  dots.bloodshed = target->get_dot( "bloodshed", p );
  dots.sic_em = target->get_dot( "sic_em", p );
}

hunter_main_pet_td_t::hunter_main_pet_td_t( player_t* target, hunter_main_pet_t* p ) : hunter_main_pet_base_td_t( target, p ) {}

action_t* hunter_main_pet_t::create_action( util::string_view name, util::string_view options_str )
{
  if ( name == "claw" ) return new        actions::basic_attack_main_t( this, "Claw", options_str );
  if ( name == "bite" ) return new        actions::basic_attack_main_t( this, "Bite", options_str );
  if ( name == "smack" ) return new       actions::basic_attack_main_t( this, "Smack", options_str );

  return hunter_main_pet_base_t::create_action( name, options_str );
}

void hunter_pet_t::init_spells()
{
  pet_t::init_spells();

  if ( !main_hand_attack )
    main_hand_attack = new actions::pet_melee_t( "melee", this );
  
  actions.beast_cleave = new actions::beast_cleave_attack_t( this );
}

void stable_pet_t::init_spells()
{
  hunter_pet_t::init_spells();

  if ( o()->talents.thundering_hooves.ok() )
    actions.thundering_hooves = new actions::stomp_t( this, "thundering_hooves", o()->talents.thundering_hooves->effectN( 1 ).percent() );

  if ( o()->tier_set.mid_s2_bm_2pc.ok() )
    actions.stomp_2pc = new actions::stomp_t( this, "stomp_2pc", o()->tier_set.mid_s2_bm_2pc->effectN( 1 ).percent() );
}

void hunter_main_pet_base_t::init_spells()
{
  main_hand_attack = new actions::main_pet_base_melee_t( "melee", this );

  stable_pet_t::init_spells();

  if ( o()->specialization() == HUNTER_BEAST_MASTERY )
  {
    actions.kill_command  = new actions::kill_command_bm_t( this, o()->talents.kill_command_bm_pet );
    actions.bestial_wrath = new actions::bestial_wrath_t( this );
    actions.wild_thrash   = new actions::wild_thrash_t( this, o()->talents.wild_thrash_pet );

    if ( o()->tier_set.mid_s3_bm_2pc.ok() )
      actions.void_nova = new actions::void_nova_t( this );
    
    if ( o() -> talents.kill_cleave.ok() )
      actions.kill_cleave = new actions::kill_cleave_t( this );

    if ( !stable_pet_t::actions.stomp && o()->talents.stomp.ok() )
      stable_pet_t::actions.stomp = new actions::stomp_t( this );

    if ( o()->talents.bloodshed.ok() )
      actions.bloodshed = new actions::bloodshed_t( this );
  }
}

void animal_companion_t::init_spells()
{
  hunter_main_pet_base_t::init_spells();
}

void hunter_main_pet_t::init_spells()
{
  hunter_main_pet_base_t::init_spells();

  if ( o()->specialization() == HUNTER_SURVIVAL )
  {
    hunter_main_pet_base_t::actions.kill_command = new actions::kill_command_sv_t( this );

    if ( o()->talents.takedown.ok() )
      actions.takedown = new actions::takedown_t( this );

    if ( o()->talents.strike_as_one.ok() )
      actions.strike_as_one = new actions::strike_as_one_t( this );

    if ( o()->talents.raptor_swipe_3.ok() && o()->talents.strike_as_one.ok() )
      actions.strike_as_one_swipe = new actions::strike_as_one_t( this, o()->talents.raptor_swipe_3->effectN( 2 ).percent() );

    if ( o()->talents.sic_em.ok() )
      actions.sic_em = new actions::sic_em_t( this );
  }
  else if ( o()->specialization() == HUNTER_BEAST_MASTERY )
  {
    if ( o()->talents.brutal_companion.ok() )
      actions.brutal_companion_ba = new actions::brutal_companion_ba_t( this, "Claw" );
  }
}

void dire_critter_t::init_spells()
{
  hunter_pet_t::init_spells();

  if ( o() -> talents.wildspeaker.ok() )
    actions.kill_command = new actions::kill_command_wildspeaker_t( this );
}

void dark_hound_t::init_spells()
{
  dire_critter_t::init_spells();

  main_hand_attack->school = SCHOOL_SHADOW;

  actions.shadow_thrash = new actions::shadow_thrash_t( this );
}

void dark_minion_t::init_spells()
{ 
  // Calling pet_t's init_spells() to skip the autoattack setup
  pet_t::init_spells();

  actions.blighted_arrow = new actions::blighted_arrow_t( this );
}

action_t* dark_minion_t::create_action( util::string_view name, util::string_view options_str )
{
  if ( name == "shoot" )
  {
    actions.shoot = new actions::shoot_t( this );
    return actions.shoot;
  }

  return hunter_pet_t::create_action( name, options_str );
}

void fenryr_t::init_spells()
{
  dire_critter_t::init_spells();

  actions.ravenous_leap = new actions::ravenous_leap_t( this );
}

void bear_t::init_spells()
{
  dire_critter_t::init_spells();

  actions.rend_flesh = new actions::rend_flesh_t( this );
}

void hunter_main_pet_base_t::init_special_effects()
{
  stable_pet_t::init_special_effects();

  if ( o() -> talents.laceration.ok() )
  {
    struct laceration_cb_t : public dbc_proc_callback_t
    {
      double bleed_amount; 
      action_t* bleed; 

      laceration_cb_t( const special_effect_t& e, double amount, action_t* bleed ) : dbc_proc_callback_t( e.player, e ),
        bleed_amount( amount ), bleed( bleed )
      {
      }

      void execute( const spell_data_t*, player_t* t, action_state_t* s ) override
      {
        if ( t && t->is_sleeping() )
          return;

        if ( s )
        {
          double amount = s->result_amount * bleed_amount;
          if ( amount > 0 )
            residual_action::trigger( bleed, t, amount );
        }
      }
    };

    auto const effect = new special_effect_t( this );
    effect -> name_str = "laceration";
    effect -> spell_id =  o()->talents.laceration_driver->id();
    effect -> proc_flags2_ = PF2_CRIT;
    special_effects.push_back( effect );

    auto cb = new laceration_cb_t( *effect, o()->talents.laceration_driver->effectN( 1 ).percent(), o()->actions.laceration );
    cb -> initialize();
  }
}

template <typename Pet, size_t N>
struct active_pets_t
{
  using data_t = std::array<Pet*, N>;

  data_t data_;
  size_t active_;

  active_pets_t( data_t d, size_t n ):
    data_( d ), active_( n )
  {}

  auto begin() const { return data_.begin(); }
  auto end() const { return data_.begin() + active_; }
};

// returns the active pets from the list 'cast' to the supplied pet type
template <typename Pet, typename... Pets>
auto active( Pets... pets_ ) -> active_pets_t<Pet, sizeof...(Pets)>
{
  Pet* pets[] = { pets_... };
  typename active_pets_t<Pet, sizeof...(Pets)>::data_t active_pets{};
  size_t active_pet_count = 0;
  for ( auto pet : pets )
  {
    if ( pet && ! pet -> is_sleeping() )
      active_pets[ active_pet_count++ ] = pet;
  }

  return { active_pets, active_pet_count };
}

} // end namespace pets

namespace events {

struct tar_trap_aoe_t : public event_t
{
  hunter_t* p;
  double x_position, y_position;

  tar_trap_aoe_t( hunter_t* p, player_t* target, timespan_t t ) :
    event_t( *p -> sim, t ), p( p ),
    x_position( target -> x_position ), y_position( target -> y_position )
  { }

  const char* name() const override
  { return "Hunter-TarTrap-Aoe"; }

  void execute() override
  {
    if ( p -> state.tar_trap_aoe == this )
      p -> state.tar_trap_aoe = nullptr;
    p -> sim -> print_debug( "{} Tar Trap at {:.3f}:{:.3f} expired ({})", p -> name(), x_position, y_position, *this );
  }
};

} // end namespace events

namespace buffs {
} // end namespace buffs

void hunter_t::trigger_bloodseeker_update()
{
  if ( !talents.bloodseeker.ok() )
    return;

  int bleeding_targets = 0;
  for ( const player_t* t : sim -> target_non_sleeping_list )
  {
    // TODO: This is in fact insufficient, as debuffs.bleeding is solely based on physical dots being applied or removed or forced with overrides.bleeding,
    // whereas it's been demonstrated with bleeds lacking other qualities, e.g., Rend Flesh before its fix to properly ignore armor in 11.2, to us apparently
    // accomplished by adding the bleed mechanic flags to both the spell and the dot effect, not applying a stack of Bloodseeker, that more stringent requirements
    // exist for Bloodseeker to count the target as "bleeding". This requirement is also apparent with the new Dire Beast behavior of 11.2, neither for which 
    // Rend Flesh was an eligible bleed until the aforesaid fix. This is further complicated by Flayed Shot, a shadow damage dot that is yet referred to as a 
    // bleed in its descriptions and has the bleed mechanic set on the ability (but not the dot effect), working as a valid candidate for Bloodseeker (though 
    // seemingly still not a candidate for 11.2 Dire Beast).
    if ( t -> is_enemy() && t -> debuffs.bleeding -> check() )
      bleeding_targets++;
  }
  bleeding_targets = std::min( bleeding_targets, buffs.bloodseeker -> max_stack() );

  const int current = buffs.bloodseeker -> check();
  if ( current < bleeding_targets )
  {
    buffs.bloodseeker -> trigger( bleeding_targets - current );
    if ( auto pet = pets.main )
      pet -> buffs.bloodseeker -> trigger( bleeding_targets - current );
  }
  else if ( current > bleeding_targets )
  {
    buffs.bloodseeker -> decrement( current - bleeding_targets );
    if ( auto pet = pets.main )
      pet -> buffs.bloodseeker -> decrement( current - bleeding_targets );
  }
}

// Currently only relevant for Survival's Outland Venom.
int hunter_t::ticking_dots( player_t* t )
{
  int dots = 0;

  if ( auto hunter_td = get_target_data( t ) )
  {
    dots += hunter_td->dots.wildfire_bomb->is_ticking();
    dots += hunter_td->dots.sanctified_armaments->is_ticking();
  }

  if ( auto pet = pets.main )
  {
    dots += pet->get_target_data( t )->dots.sic_em->is_ticking();
  }

  if ( auto bear = pets.bear.active_pet() )
  {
    dots += bear->get_target_data( t )->dots.rend_flesh->is_ticking();
  }

  return dots;
}

void hunter_t::trigger_outland_venom_update()
{
  if ( !talents.outland_venom.ok() )
    return;

  for ( player_t* t : sim->target_non_sleeping_list )
  {
    if ( t->is_enemy() )
    {
      auto td = get_target_data( t );
      int current = td->debuffs.outland_venom->check();
      int new_stacks = ticking_dots( t );

      new_stacks = std::min( new_stacks, td->debuffs.outland_venom->max_stack() );

      if ( current < new_stacks )
        td->debuffs.outland_venom->trigger( new_stacks - current );
      else if ( current > new_stacks )
        td->debuffs.outland_venom->decrement( current - new_stacks );
    }
  }
}

void hunter_t::consume_trick_shots()
{
  if ( buffs.volley -> up() )
    return;

  buffs.trick_shots -> decrement();
}

void hunter_t::consume_precise_shots()
{
  if ( !talents.precise_shots.ok() || !buffs.precise_shots->check() )
    return;

  cooldowns.aimed_shot->adjust( -talents.focused_aim->effectN( 1 ).time_value() );
  buffs.stargazer->trigger();
  buffs.precise_shots->expire();
}

// BracketSim legacy (27 Sep 2026): upstream shadowlands hunter_t::trigger_wild_spirits.
void hunter_t::legacy_trigger_wild_spirits( const action_state_t* s )
{
  if ( !actions.legacy_wild_spirits_proc || !buffs.legacy_wild_spirits || !buffs.legacy_wild_spirits->check() )
    return;
  if ( s->chain_target != 0 )
    return;
  if ( !action_t::result_is_hit( s->result ) )
    return;

  actions.legacy_wild_spirits_proc->execute_on_target( s->target );

  // Fragments of the Elder Antlers (356375): fewer than effect 2's targets hit -> effect 1's chance of a second proc.
  if ( !shadowlands_legacy.elder_antlers )
    return;
  auto rune = find_spell( 356375 );
  if ( actions.legacy_wild_spirits_proc->num_targets_hit < rune->effectN( 2 ).base_value() &&
       rng().roll( rune->effectN( 1 ).percent() ) )
    actions.legacy_wild_spirits_proc->execute_on_target( s->target );
}

void hunter_t::trigger_eagles_mark( player_t* target, bool sentinel, bool force )
{
  if ( !talents.sentinel.ok() && !specs.spotters_mark_data.ok() )
    return;

  if ( force )
  {
    auto td = get_target_data( target );
    sentinel ? td->debuffs.sentinels_mark->trigger() : td->debuffs.spotters_mark->trigger();
    if ( talents.spotters_mark_rapid_fire_debuff.ok() )
    {
      td->debuffs.spotters_mark_rapid_fire->trigger();
    }

    procs.eagles_mark->occur();

    // 2026-10-22: Moon's Blessing reduces the cooldown of Aimed Shot by 2 sec per Sentinel's Mark instead of 1 sec.
    cooldowns.aimed_shot->adjust( -talents.moons_blessing->effectN( 2 ).time_value() * ( bugs ? 2 : 1 ) );
    cooldowns.wildfire_bomb->adjust( -talents.moons_blessing->effectN( 3 ).time_value() );

    return;
  }

  auto spec = specialization();
  double chance = 0;
  double lunar_calling_bonus = talents.lunar_calling->effectN( spec == HUNTER_MARKSMANSHIP ? 1 : 2 ).percent();

  if ( spec == HUNTER_MARKSMANSHIP )
  {
    chance += specs.spotters_mark_data->effectN( 1 ).percent();

    // 2026-01-15: Moon's Blessing spell data is applied to Survival but not Marksmanship, so do it manually.
    chance += talents.moons_blessing->effectN( 1 ).percent();

    if ( buffs.trueshot->check() )
    {
      if ( talents.feathered_frenzy.ok() )
        chance *= 1 + talents.feathered_frenzy->effectN( 1 ).percent();

      chance += lunar_calling_bonus;
    }
  }
  else if ( spec == HUNTER_SURVIVAL )
  {
    chance += talents.sentinel->effectN( 1 ).percent();

    if ( buffs.takedown->check() )
      chance += lunar_calling_bonus;
  }

  if ( rng().roll( chance ) )
  {
    auto td = get_target_data( target );
    sentinel ? td->debuffs.sentinels_mark->trigger() : td->debuffs.spotters_mark->trigger();
    if ( talents.spotters_mark_rapid_fire_debuff.ok() )
    {
      td->debuffs.spotters_mark_rapid_fire->trigger();
    }

    procs.eagles_mark->occur();

    // 2026-10-22: Moon's Blessing reduces the cooldown of Aimed Shot by 2 sec per Sentinel's Mark instead of 1 sec.
    cooldowns.aimed_shot->adjust( -talents.moons_blessing->effectN( 2 ).time_value() * ( bugs ? 2 : 1 ) );
    cooldowns.wildfire_bomb->adjust( -talents.moons_blessing->effectN( 3 ).time_value() );
  }
}

void hunter_t::trigger_huntmasters_call()
{
  if ( !talents.huntmasters_call.ok() )
    return;

  buffs.huntmasters_call->trigger();
  if ( buffs.huntmasters_call->at_max_stacks() )
  {
    buffs.huntmasters_call->expire();
    if ( rng().roll( 0.5 ) )
    {
      buffs.summon_fenryr->trigger();
      pets.fenryr.despawn();
      make_event( sim, [ this ]() { pets.fenryr.spawn( buffs.summon_fenryr->buff_duration() ); } );
    }
    else
    {
      buffs.summon_hati->trigger();
      pets.hati.despawn();
      pets.hati.spawn( buffs.summon_hati->buff_duration() );
    }
  }
}

void hunter_t::trigger_deathblow( bool activated )
{
  if ( !talents.deathblow_buff.ok() )
    return;

  procs.deathblow->occur();
  // Kill Shot/Black Arrow is set up by default to require reacting to Deathblow,
  // and Deathblow by default is set to be reactable and non activated to force reactions and aura delay,
  // so that needs to be temporarily flipped here for the one case it's considered immediately available after pressing Trueshot.
  if ( activated )
  {
    buffs.deathblow->reactable = false;
    buffs.deathblow->activated = true;
    buffs.deathblow->trigger();
    buffs.deathblow->reactable = true;
    buffs.deathblow->activated = false;
  }
  else
  {
    buffs.deathblow->trigger();
  }

  talents.black_arrow.ok() ? cooldowns.black_arrow->reset( !activated ) : cooldowns.kill_shot->reset( !activated );
}

void hunter_t::trigger_lunar_storm( player_t* target )
{
  if ( !talents.lunar_storm.ok() )
    return;

  for ( int i = 1; i <= as<int>( talents.lunar_storm->effectN( 1 ).base_value() ); i++ )
  {
    // No spell data for the Lunar Storm interval, it was ~150ms in testing.
    make_event( sim, 150_ms * i, [ this, target ]() { actions.lunar_storm->execute_on_target( target ); } );
  }
}

bool hunter_t::consume_howl_of_the_pack_leader( player_t* target )
{
  int up = 0;

  if ( buffs.howl_of_the_pack_leader_wyvern->check() )
  {
    up++;
    buffs.wyverns_cry->trigger( as<int>( talents.howl_of_the_pack_leader->effectN( 3 ).base_value() ) );
    buffs.howl_of_the_pack_leader_wyvern->expire();
  }

  if ( buffs.howl_of_the_pack_leader_boar->check() )
  {
    up++;
    actions.boar_charge->execute_on_target( target );
    buffs.howl_of_the_pack_leader_boar->expire();
  }

  if ( buffs.howl_of_the_pack_leader_bear->check() )
  {
    up++;
    pets.bear.spawn( talents.howl_of_the_pack_leader_bear_summon->duration() );

    if ( talents.ursine_fury.ok() )
    {
      for ( int i = 0; i < as<int>( talents.ursine_fury->effectN( 1 ).base_value() ); i++ )
        spawn_dire_beast( talents.dire_beast_summon->duration() );
    }

    buffs.howl_of_the_pack_leader_bear->expire();
  }

  if ( up )
  {
    // 2026-10-22: Pack Mentality reduces the cooldown of Barbed Shot by the Wildfire Bomb value (6 sec per Beast) instead of its own (4 sec).
    cooldowns.barbed_shot->adjust( -talents.pack_mentality->effectN( bugs ? 3 : 2 ).time_value() * up );
    cooldowns.wildfire_bomb->adjust( -talents.pack_mentality->effectN( 3 ).time_value() * up );

    if ( buffs.stampede_incoming->check() )
    {
      buffs.stampede_incoming->expire();
      buffs.stampede->trigger();
      actions.stampede->execute_on_target( target );
    }
  }

  return up;
}

void hunter_t::trigger_howl_of_the_pack_leader()
{
  if ( state.howl_of_the_pack_leader_next_beast == WYVERN )
  {
    state.howl_of_the_pack_leader_next_beast = BOAR;
    buffs.howl_of_the_pack_leader_wyvern->trigger();
  }
  else if ( state.howl_of_the_pack_leader_next_beast == BOAR )
  {
    state.howl_of_the_pack_leader_next_beast = BEAR;
    buffs.howl_of_the_pack_leader_boar->trigger();
  }
  else if ( state.howl_of_the_pack_leader_next_beast == BEAR )
  {
    state.howl_of_the_pack_leader_next_beast = WYVERN;
    buffs.howl_of_the_pack_leader_bear->trigger();
  }
}

void hunter_t::trigger_natures_ally_3()
{
  if ( talents.natures_ally_3.ok() )
    buffs.natures_ally_3->trigger();
}

void hunter_t::spawn_dire_beast( timespan_t base_duration, bool force_hound )
{
  util::string_view name = "Dire Beast";

  bool dark_hound = false;

  timespan_t summon_duration  = 0_ms;
  int base_attacks_per_summon = 0;

  if ( talents.corpsecaller_hound_summon.ok() 
    && ( force_hound || rng().roll( talents.corpsecaller->effectN( 1 ).percent() ) ) )
  {
    dark_hound = true;
    name = "Dark Hound";
  }

  std::tie( summon_duration, base_attacks_per_summon ) = pets::dire_beast_duration( this, base_duration );

  if ( dark_hound )
    pets.dark_hound.spawn( summon_duration );
  else
    pets.dire_beast.spawn( summon_duration );

  sim->print_debug( "{} summoned with {} autoattacks", name, base_attacks_per_summon );

  trigger_huntmasters_call();
}

player_t* hunter_t::get_hydra_target( player_t* primary_target )
{
  if ( !talents.aspect_of_the_hydra.ok() )
    return nullptr;

  if ( sim->target_non_sleeping_list.size() < 2 )
    return nullptr;

  if ( state.aspect_of_the_hydra_target && state.aspect_of_the_hydra_target != primary_target )
    return state.aspect_of_the_hydra_target;

  player_t* candidate = nullptr;
  hunter_td_t* candidate_td = nullptr;

  // rank all enemies that are not the current primary target of the cast
  for ( auto* t : sim->target_non_sleeping_list )
  {
    if ( t->is_enemy() && t != primary_target )
    {
      if ( !candidate )
      {
        candidate = t;
        candidate_td = get_target_data( t );
      }
      else
      {
        hunter_td_t* td = get_target_data( t );
        if ( td->hydra_priority < candidate_td->hydra_priority )
        {
          candidate = t;
          candidate_td = td;
        }
      }
    }
  }

  state.aspect_of_the_hydra_target = candidate;

  return candidate;
}

// ==========================================================================
// Hunter Attacks
// ==========================================================================

namespace attacks
{

template <typename Base>
struct auto_attack_base_t : hunter_action_t<Base>
{
private:
  using ab = hunter_action_t<Base>;

public:
  bool first = true;

  auto_attack_base_t( util::string_view n, hunter_t* p, const spell_data_t* s = spell_data_t::nil() ) :
    ab( n, p, s )
  {
    ab::allow_class_ability_procs = ab::not_a_proc = true;
    ab::background = ab::repeating = true;
    ab::interrupt_auto_attack = false;
    ab::special = false;
    ab::trigger_gcd = 0_ms;

    ab::weapon = &( p -> main_hand_weapon );
    ab::base_execute_time = ab::weapon -> swing_time;
  }

  void reset() override
  {
    ab::reset();
    first = true;
  }

  timespan_t execute_time() const override
  {
    if ( !ab::player -> in_combat )
      return 10_ms;
    if ( first )
      return 100_ms;
    return ab::execute_time();
  }

  void execute() override
  {
    first = false;
    ab::execute();
  }
};

// Auto Shot ================================================================

struct auto_shot_base_t : public auto_attack_base_t<ranged_attack_t>
{
  struct state_t : public action_state_t
  {
    using action_state_t::action_state_t;

    proc_types2 cast_proc_type2() const override
    {
      // Auto Shot seems to trigger Meticulous Scheming
      // (and possibly other effects that care about casts).
      return PROC2_CAST_DAMAGE;
    }
  };

  double snakeskin_quiver_chance = 0;
  double lock_and_load_chance = 0;

  auto_shot_base_t( util::string_view n, hunter_t* p, const spell_data_t* s ) : auto_attack_base_t( n, p, s )
  {
    snakeskin_quiver_chance = p->talents.snakeskin_quiver->effectN( 1 ).percent();
    lock_and_load_chance = p->talents.lock_and_load->effectN( 1 ).percent();
  }

  action_state_t* new_state() override
  {
    return new state_t( this, target );
  }

  void execute() override
  {
    auto_attack_base_t::execute();

    if ( rng().roll( snakeskin_quiver_chance ) )
    {
      p()->procs.snakeskin_quiver->occur();
      p()->actions.snakeskin_quiver->execute_on_target( target );
    }
  }

  void impact( action_state_t* s ) override
  {
    auto_attack_base_t::impact( s );

    if ( rng().roll( lock_and_load_chance ) )
    {
      p()->buffs.lock_and_load->trigger();
    }

    // BracketSim legacy compatibility: Brutal Projectiles arms off Auto Shot.
    if ( p()->legacy_conduits.has( 189 ) )
      p()->buffs.legacy_brutal_projectiles->trigger();

    if ( p()->talents.lethal_barbs.ok() && p()->rppm.lethal_barbs->trigger() )
    {
      double amount = p()->talents.lethal_barbs_energize->effectN( 1 ).base_value();

      p()->resource_gain( RESOURCE_FOCUS, amount, p()->gains.lethal_barbs, this );
      p()->trigger_aura_applied_callbacks( p()->proc_data_entries.lethal_barbs_energize, p() );
      for ( auto pet : pets::active<pets::hunter_main_pet_base_t>( p()->pets.main, p()->pets.animal_companion ) )
        pet->resource_gain( RESOURCE_FOCUS, amount, p()->gains.lethal_barbs, this );
    }
  }

  double action_multiplier() const override
  {
    double am = auto_attack_base_t::action_multiplier();

    if ( player -> buffs.heavens_nemesis )
      am *= 1 + player -> buffs.heavens_nemesis -> stack_value();

    return am;
  }
};

struct auto_shot_t : public auto_shot_base_t
{
  auto_shot_t(hunter_t* p) : auto_shot_base_t( "auto_shot", p, p->specs.auto_shot )
  {
  }
};

//==============================
// Shared attacks
//==============================

struct residual_bleed_base_t : public residual_action::residual_periodic_action_t<hunter_ranged_attack_t>
{
  residual_bleed_base_t( util::string_view n, hunter_t* p, const spell_data_t* s )
    : residual_periodic_action_t( n, p, s )
  {
  }

  double base_ta( const action_state_t* s ) const override
  {
    double amount = residual_periodic_action_t::base_ta( s );
    
    if ( affected_by.unnatural_causes.tick )
    {
      amount *= 1 + p()->talents.unnatural_causes->effectN( 1 ).percent();

      if ( target->health_percentage() < p()->talents.unnatural_causes->effectN( 3 ).base_value() )
        amount *= 1.0476;
    }

    return amount;
  }
};

// Steady Shot ========================================================================

struct steady_shot_t: public hunter_ranged_attack_t
{
  steady_shot_t( hunter_t* p, util::string_view options_str ):
    hunter_ranged_attack_t( "steady_shot", p, p -> specs.steady_shot )
  {
    parse_options( options_str );

    energize_type = action_energize::ON_CAST;
    energize_resource = RESOURCE_FOCUS;
    energize_amount = p->specs.steady_shot_energize->effectN( 1 ).base_value();

    if ( p->talents.barbed_shot.ok() )
      background = true;
  }

  void execute() override
  {
    hunter_ranged_attack_t::execute();

    p()->cooldowns.aimed_shot->adjust( -data().effectN( 2 ).time_value() );

    if ( p()->bracketsim_deadly_aim && rng().roll( 0.15 ) )
      p()->bracketsim_deadly_aim->trigger();
  }

  void impact( action_state_t* s ) override
  {
    hunter_ranged_attack_t::impact( s );

    // Legacy Azerite: Steady Aim stacks up for the next Aimed Shot.
    if ( p()->legacy_azerite.steady_aim.ok() )
      td( s->target )->debuffs.legacy_steady_aim->trigger();
  }
};

// Arcane Shot ========================================================================

struct arcane_shot_base_t: public hunter_ranged_attack_t
{
  struct state_data_t
  {
    bool empowered_by_precise_shots = false;

    friend void sc_format_to( const state_data_t& data, fmt::format_context::iterator out )
    {
      fmt::format_to( out, "empowered_by_precise_shots={}", data.empowered_by_precise_shots );
    }
  };
  using state_t = hunter_action_state_t<state_data_t>;

  arcane_shot_base_t( util::string_view n, hunter_t* p ) : hunter_ranged_attack_t( n, p, p->specs.arcane_shot ) {}

  double composite_da_multiplier( const action_state_t* s ) const override
  {
    double am = hunter_ranged_attack_t::composite_da_multiplier( s );

    am *= 1 + p()->buffs.precise_shots->check_stack_value();

    return am;
  }

  void execute() override
  {
    hunter_ranged_attack_t::execute();

    p()->consume_precise_shots();
  }

  void impact( action_state_t* s ) override
  {
    hunter_ranged_attack_t::impact( s );

    if ( debug_cast<state_t*>( s )->empowered_by_precise_shots )
    {
      if ( p()->tier_set.mid_s1_mm_4pc.ok() && p()->rppm.let_fly->trigger() )
      {
        make_event( sim, 300_ms, [ this ]() { p()->actions.let_fly->execute_on_target( target ); } );
      }
    }
  }

  action_state_t* new_state() override
  {
    return new state_t( this, target );
  }

  double composite_crit_chance() const override
  {
    double cc = hunter_ranged_attack_t::composite_crit_chance();

    if ( p()->talents.critical_precision.ok() && p()->buffs.precise_shots->up() )
    {
      cc += p()->talents.critical_precision->effectN( 1 ).percent();
    }

    return cc;
  }

  void snapshot_internal( action_state_t* s, unsigned flags, result_amount_type rt ) override
  {
    hunter_ranged_attack_t::snapshot_internal( s, flags, rt );

    debug_cast<state_t*>( s )->empowered_by_precise_shots = p()->buffs.precise_shots->up();
  }
};

struct arcane_shot_t : public arcane_shot_base_t
{
  arcane_shot_t( hunter_t* p, util::string_view options_str ) : arcane_shot_base_t( "arcane_shot", p )
  {
    parse_options( options_str );
  }

  void impact( action_state_t* s ) override
  {
    arcane_shot_base_t::impact( s );

    if ( debug_cast<state_t*>( s )->empowered_by_precise_shots )
    {
      p()->trigger_eagles_mark( s->target, p()->talents.sentinel.ok() );
    }
  }

  double cost_pct_multiplier() const override
  {
    double c = arcane_shot_base_t::cost_pct_multiplier();

    if ( p()->buffs.precise_shots->check() )
      c *= 1 + p()->talents.precise_shots_buff->effectN( 3 ).percent();

    return c;
  }
};

// Counter Shot (Marksmanship/Beast Mastery Talent) ===========================================================

struct counter_shot_t : public hunter_ranged_attack_t
{
  counter_shot_t( hunter_t* p, util::string_view options_str ) : hunter_ranged_attack_t( "counter_shot", p, p->talents.counter_shot )
  {
    parse_options( options_str );

    may_miss = may_block = may_dodge = may_parry = false;
    is_interrupt = true;
  }

  void impact( action_state_t* s ) override
  {
    if( s->target->debuffs.casting->check() && p()->talents.disruptive_rounds.ok() )
      p()->resource_gain( RESOURCE_FOCUS, p()->talents.disruptive_rounds->effectN( 1 ).base_value(), p()->gains.disruptive_rounds,  this );

    hunter_ranged_attack_t::impact( s );
  }

  bool target_ready( player_t* candidate_target ) override
  {
    if ( !candidate_target->debuffs.casting || !candidate_target->debuffs.casting->check() ) return false;
    return hunter_ranged_attack_t::target_ready( candidate_target );
  }
};

// Kill Shot (Hunter Talent) ====================================================================

// BracketSim legacy compatibility: Pouch of Razor Fragments. Kill Shot spends
// Flayer's Mark to leave a bleed worth effect 1 of the damage it just dealt.
struct legacy_razor_fragments_t : public residual_action::residual_periodic_action_t<hunter_ranged_attack_t>
{
  legacy_razor_fragments_t( util::string_view n, hunter_t* p )
    : residual_periodic_action_t( n, p, p->find_spell( 356620 ) )
  {
    aoe = -1;
  }
};

struct kill_shot_base_t : hunter_ranged_attack_t
{
  double health_threshold_pct;

  struct state_data_t
  {
    bool empowered_by_precise_shots = false;

    friend void sc_format_to( const state_data_t& data, fmt::format_context::iterator out )
    {
      fmt::format_to( out, "empowered_by_precise_shots={}", data.empowered_by_precise_shots );
    }
  };

  using state_t = hunter_action_state_t<state_data_t>;

  action_t* legacy_razor_fragments = nullptr;

  kill_shot_base_t( util::string_view n, hunter_t* p, spell_data_ptr_t s ) :
    hunter_ranged_attack_t( n, p, s ),
    health_threshold_pct( p -> talents.kill_shot -> effectN( 2 ).base_value() )
  {
    // BracketSim legacy compatibility: Pouch of Razor Fragments.
    if ( p->shadowlands_legacy.pouch_of_razor_fragments )
    {
      legacy_razor_fragments =
          p->get_background_action<legacy_razor_fragments_t>( "pouch_of_razor_fragments" );
      add_child( legacy_razor_fragments );
    }
  }


  void execute() override
  {
    hunter_ranged_attack_t::execute();

    p()->consume_precise_shots();
  }

  void impact( action_state_t* s ) override
  {
    hunter_ranged_attack_t::impact( s );

    // BracketSim legacy compatibility: Pouch of Razor Fragments spends Flayer's
    // Mark to leave a bleed worth effect 1 of the damage just dealt.
    if ( p()->buffs.legacy_flayers_mark->check() )
    {
      if ( legacy_razor_fragments )
      {
        double amount = s->result_amount * p()->find_spell( 356618 )->effectN( 1 ).percent();
        if ( amount > 0 )
          residual_action::trigger( legacy_razor_fragments, s->target, amount );
      }

      // Kill Shot spends Flayer's Mark whether or not the runeforge is worn.
      // An earlier pass nested this decrement inside the runeforge test, so a
      // character with the covenant but not the legendary kept the buff for its
      // whole duration and got several free, empowered Kill Shots from one proc.
      p()->buffs.legacy_flayers_mark->decrement();
    }

    // BracketSim legacy compatibility: Empowered Release (conduit 139) is spent
    // by the Kill Shot it empowered. Shadowlands decremented it beside Flayer's
    // Mark and unconditionally, because the two buffs have different durations
    // and either can outlive the other.
    p()->buffs.legacy_empowered_release->decrement();

    if ( debug_cast<state_t*>( s )->empowered_by_precise_shots )
    {
      // 2026-07-22: Kill Shot and Black Arrow cannot trigger Let Fly (MID1 MM 4pc)
      if ( !p()->bugs && p()->tier_set.mid_s1_mm_4pc.ok() && p()->rppm.let_fly->trigger() )
      {
        make_event( sim, 300_ms, [ this ]() { p()->actions.let_fly->execute_on_target( target ); } );
      }
    }
  }

  double cost() const override
  {
    if ( p()->buffs.deathblow->up() )
      return 0;

    return hunter_ranged_attack_t::cost();
  }

  double cost_pct_multiplier() const override
  {
    double c = hunter_ranged_attack_t::cost_pct_multiplier();

    if ( p()->buffs.precise_shots->check() )
      c *= 1 + p()->talents.precise_shots_buff->effectN( 3 ).percent();

    return c;
  }

  double composite_da_multiplier( const action_state_t* s ) const override
  {
    double am = hunter_ranged_attack_t::composite_da_multiplier( s );
  
    // Can't use check_stack_value() as Kill Shot uses a different effect for its mod
    am *= 1 + ( p()->buffs.precise_shots->check() * p()->talents.precise_shots_buff->effectN( 2 ).percent() );  

    return am;
  }

  double composite_crit_chance() const override
  {
    double cc = hunter_ranged_attack_t::composite_crit_chance();

    if ( p()->talents.critical_precision.ok() && p()->buffs.precise_shots->up() )
    {
      cc += p()->talents.critical_precision->effectN( 1 ).percent();
    }

    return cc;
  }

  action_state_t* new_state() override
  {
    return new state_t( this, target );
  }

  void snapshot_internal( action_state_t* s, unsigned flags, result_amount_type rt ) override
  {
    hunter_ranged_attack_t::snapshot_internal( s, flags, rt );

    debug_cast<state_t*>( s )->empowered_by_precise_shots = p()->buffs.precise_shots->up();
  }

  bool target_ready( player_t* candidate_target ) override
  {
    // BracketSim legacy compatibility: Flayer's Mark lets Kill Shot be used at
    // any health, which is the whole point of the Flayed Shot pairing.
    return hunter_ranged_attack_t::target_ready( candidate_target ) &&
           ( candidate_target->health_percentage() <= health_threshold_pct ||
             p()->buffs.legacy_flayers_mark->check() );
  }

  double action_multiplier() const override
  {
    double am = hunter_ranged_attack_t::action_multiplier();

    // BracketSim legacy compatibility: Empowered Release (conduit 139).
    am *= 1.0 + p()->buffs.legacy_empowered_release->check_value();

    return am;
  }

  bool ready() override
  {
    // Force the cooldown reset reaction because apparently that was just implemented for apl checks :/
    return hunter_ranged_attack_t::ready() && cooldown->reset_react <= sim->current_time();
  }

  std::unique_ptr<expr_t> create_expression( util::string_view expression_str ) override
  {
    if ( expression_str == "ready" )
    {
      return make_fn_expr( expression_str, [ this ] {
        // Must meet both ready() and target_ready() conditions to be considered ready:
        // ready(): Must either be off cooldown normally (does not need to be reacted to) or reset by a Deathblow (must be reacted to).
        // target_ready(): Must either be within the proper health thresholds or have had an active Deathblow longer than the reaction period.
        return ready() && target_ready( target );
      } );
    }

    return hunter_ranged_attack_t::create_expression( expression_str );
  }
};

struct kill_shot_t : public kill_shot_base_t
{
  kill_shot_t( hunter_t* p, util::string_view options_str )
    : kill_shot_base_t( "kill_shot", p, p->talents.kill_shot )
  {
    if ( p->talents.black_arrow.ok() )
      background = true;
    
    parse_options( options_str );
  }

  void execute() override
  {
    kill_shot_base_t::execute();

    p()->buffs.deathblow->expire();
  }

  void impact( action_state_t* s ) override
  {
    kill_shot_base_t::impact( s );

    if ( debug_cast<state_t*>( s )->empowered_by_precise_shots )
    {
      p()->trigger_eagles_mark( s->target, p()->talents.sentinel.ok() );
    }
  }

  bool target_ready( player_t* candidate_target ) override
  {
    return kill_shot_base_t::target_ready( candidate_target ) || p()->buffs.deathblow->may_react();
  }
};

// Moonlight Chakram (Sentinel) ======================================================

struct moonlight_chakram_t final : public hunter_ranged_attack_t
{
  struct damage_t final : hunter_ranged_attack_t
  {
    unsigned int bounce_tally = 0;

    damage_t( util::string_view n, hunter_t* p ) : hunter_ranged_attack_t( n, p, p->talents.moonlight_chakram_damage )
    {
      background = dual = true;
    }

    void impact( action_state_t* s ) override
    {
      hunter_ranged_attack_t::impact( s );

      bounce_tally++;
    }

    double composite_da_multiplier( const action_state_t* s ) const override
    {
      double am = hunter_ranged_attack_t::composite_da_multiplier( s );

      // Moonlight Chakram has a unique Tip buff and is not affected by base Tip (260286) so apply it here.
      if ( p()->buffs.tip_of_the_spear_chakram->up() )
        am *= 1 + p()->talents.tip_of_the_spear_chakram_buff->effectN( 1 ).percent();

      if ( p()->talents.radiant_edge.ok() )
      {
        // Radiant Edge also affects the first hit so calc using tally + 1.
        am *= pow( 1 + p()->talents.radiant_edge->effectN( 1 ).percent(), bounce_tally + 1 );
      }

      return am;
    }
  };

  struct twilight_requiem_t final : hunter_ranged_attack_t
  {
    twilight_requiem_t( util::string_view n, hunter_t* p ) : hunter_ranged_attack_t( n, p, p->talents.twilight_requiem_damage )
    {
      background = dual = true;
      aoe = -1;
      reduced_aoe_targets = p->talents.twilight_requiem->effectN( 1 ).base_value();
    }
  };

  damage_t* damage = nullptr;
  twilight_requiem_t* twilight_requiem = nullptr;

  moonlight_chakram_t( hunter_t* p, util::string_view options_str ) 
    : hunter_ranged_attack_t( "moonlight_chakram", p, p->talents.moonlight_chakram_spell ),
      damage( p->get_background_action<damage_t>( "moonlight_chakram_damage" ) ), 
      twilight_requiem( p->get_background_action<twilight_requiem_t>( "twilight_requiem" ) ) 
  {
    parse_options( options_str );
    add_child( damage );
    add_child( twilight_requiem );

    aoe = 0;
  }

  bool ready() override
  {
    return hunter_ranged_attack_t::ready() && p()->buffs.moonlight_chakram->check();
  }

  void execute() override
  {
    hunter_ranged_attack_t::execute();

    if ( p()->buffs.tip_of_the_spear->check() )
    {
      p()->buffs.tip_of_the_spear->decrement();
      p()->buffs.stargazer->trigger();
      p()->buffs.tip_of_the_spear_chakram->trigger();

      // 2026-01-23: Chakram cannot proc Sentinel's Mark
      if ( p()->cooldowns.strike_as_one->up() )
      {
        if ( auto pet = p()->pets.main; pet && pet->actions.strike_as_one )
        {
          pet->actions.strike_as_one->execute_on_target( target );
          p()->cooldowns.strike_as_one->start();
        }
      }
    }

    damage->bounce_tally = 0;

    p()->buffs.moonlight_chakram->expire();

    if ( p()->talents.stalk_and_strike.ok() )
    {
      p()->buffs.lock_and_load->trigger();
      p()->cooldowns.wildfire_bomb->adjust( -p()->talents.stalk_and_strike->effectN( 1 ).time_value() );
    }
  }

  void impact( action_state_t* s ) override
  {
    hunter_ranged_attack_t::impact( s );

    auto tl = target_list();
    unsigned int bounce_limit = as<unsigned int>( p()->talents.moonlight_chakram_spell->effectN( 2 ).base_value() );

    // Chakram bounce interval is 640ms for single target and ~130ms for multi-target.
    timespan_t bounce_interval = tl.size() == 1 ? 640_ms : 130_ms;
    // 2026-01-23: Spell data count doesn't include the initial hit so use <= in the loop.
    for ( unsigned int bounce = 0; bounce <= bounce_limit; bounce++ )
    {
      timespan_t time = bounce_interval * bounce;
      make_event( sim, time, [ this, tl, bounce ]() { damage->execute_on_target( tl[ bounce % tl.size() ] ); } );

      if ( bounce == bounce_limit )
      {
        if ( p()->talents.twilight_requiem.ok() )
          make_event( sim, time, [ this, s ]() { twilight_requiem->execute_on_target( s->target ); } );

        make_event( sim, time, [ this ]() { p()->buffs.tip_of_the_spear_chakram->expire(); } );
      }
    }
  }
};

// Sanctified Armaments (Sentinel) ===================================================
struct sanctified_armaments_t : public residual_action::residual_periodic_action_t<hunter_ranged_attack_t>
{
  sanctified_armaments_t( util::string_view n, hunter_t* p )
    : residual_periodic_action_t( n, p, p->talents.sanctified_armaments_dot )
  {
    background = dual = true;
    may_crit = false;
  }
};

// Black Arrow (Dark Ranger) =========================================================

struct black_arrow_base_t : public kill_shot_base_t
{
  struct black_arrow_dot_t : public hunter_ranged_attack_t
  {
    black_arrow_dot_t( util::string_view n, hunter_t* p ) : hunter_ranged_attack_t( n, p, p->talents.black_arrow_dot )
    {
      background = dual = true;
      hasted_ticks = false;
    }

    void tick( dot_t* d ) override
    {
      hunter_ranged_attack_t::tick( d );

      if ( p()->talents.corpsecaller_minion_summon.ok() && p()->rppm.corpsecaller->trigger() )
        p()->pets.dark_minion.spawn( p()->talents.corpsecaller_minion_summon->duration() );
    }
  };

  struct bleak_powder_t : public hunter_ranged_attack_t
  {
    struct
    {
      black_arrow_dot_t* dot = nullptr;
      size_t targets         = 0;
    } umbral_reach;

    bleak_powder_t( util::string_view n, hunter_t* p ) : hunter_ranged_attack_t( n, p, p->talents.bleak_powder_spell )
    {
      background = dual      = true;
      aoe                    = -1;
      reduced_aoe_targets    = p->talents.bleak_powder->effectN( 2 ).base_value();
      target_filter_callback = secondary_targets_only();

      if ( p->talents.umbral_reach.ok() )
      {
        umbral_reach.dot     = p->get_background_action<black_arrow_dot_t>( "black_arrow_dot" );
        umbral_reach.targets = as<size_t>( p->talents.umbral_reach->effectN( 2 ).base_value() );
      }
    }

    void impact( action_state_t* s ) override
    {
      hunter_ranged_attack_t::impact( s );

      if ( umbral_reach.dot )
      {
        umbral_reach.dot->execute_on_target( s->target );
        if ( s->chain_target == 0 && s->n_targets >= umbral_reach.targets )
        {
          if ( p()->specialization() == HUNTER_BEAST_MASTERY && p()->talents.beast_cleave.ok() )
          {
            p()->buffs.beast_cleave->trigger();
            for ( auto pet : pets::active<pets::hunter_pet_t>( p()->pets.main, p()->pets.animal_companion, p()->pets.natures_ally_pet.active_pet() ) )
              pet->buffs.beast_cleave->trigger();
          }
          else if ( p()->specialization() == HUNTER_MARKSMANSHIP && p()->talents.trick_shots.ok() )
            p()->buffs.trick_shots->trigger();
        }
      }
    }
  };

  bleak_powder_t* bleak_powder = nullptr;
  black_arrow_dot_t* dot;

  double lower_health_threshold_pct;
  double upper_health_threshold_pct;

  black_arrow_base_t( util::string_view n, hunter_t* p, const spell_data_t* s ) : kill_shot_base_t( n, p, s ), 
    dot( p->get_background_action<black_arrow_dot_t>( "black_arrow_dot" ) ),
    lower_health_threshold_pct( p->talents.black_arrow_spell->effectN( 2 ).base_value() ),
    upper_health_threshold_pct( p->talents.black_arrow_spell->effectN( 3 ).base_value() )
  {
    impact_action = dot;

    if ( p->talents.bleak_powder.ok() )
      bleak_powder = p->get_background_action<bleak_powder_t>( "bleak_powder" );
  }

  void execute() override
  {
    kill_shot_base_t::execute();

    if ( rng().roll( p()->talents.ebon_bowstring->effectN( 1 ).percent() ) )
    {
      switch ( p()->specialization() )
      {
        case HUNTER_BEAST_MASTERY:
          p()->trigger_deathblow();
          break;

        case HUNTER_MARKSMANSHIP:
          p()->buffs.death_bringer->trigger();
          break;

        default:
          break;
      }
    }
  }

  void impact( action_state_t* s ) override
  {
    kill_shot_base_t::impact( s );

    if ( bleak_powder && p()->cooldowns.bleak_powder->up() )
    {
      bleak_powder->execute_on_target( s->target );
      p()->cooldowns.bleak_powder->start();
    }
  }

  bool target_ready( player_t* candidate_target ) override
  {
    /* Black Arrow has different target ready conditionals than regular Kill Shot, so we don't call Kill Shot base. */
    return hunter_ranged_attack_t::target_ready( candidate_target ) &&
           ( candidate_target->health_percentage() <= lower_health_threshold_pct ||
             candidate_target->health_percentage() >= upper_health_threshold_pct );
  }
};

struct black_arrow_t final : public black_arrow_base_t
{
  // Withering Fire (Dark Ranger) =========================================================
  struct withering_fire_t final : hunter_ranged_attack_t
  {
    black_arrow_dot_t* dot;

    withering_fire_t( util::string_view n, hunter_t* p ) : hunter_ranged_attack_t( n, p, p->talents.withering_fire_black_arrow ),
      dot( p->get_background_action<black_arrow_dot_t>( "black_arrow_dot" ) )
    {
      background = dual = true;
      impact_action = dot;
    }
  };

  struct
  {
    int count = 0;
    timespan_t interval = 0_ms;
    withering_fire_t* action = nullptr;
  } withering_fire;

  black_arrow_t( hunter_t* p, util::string_view options_str ) : black_arrow_base_t( "black_arrow", p, p->talents.black_arrow_spell )
  {
    parse_options( options_str );

    if ( p->talents.withering_fire.ok() )
    {
      withering_fire.count = as<int>( p->talents.withering_fire->effectN( 3 ).base_value() );
      withering_fire.interval = p->talents.withering_fire->effectN( 2 ).time_value();
      withering_fire.action = p->get_background_action<withering_fire_t>( "black_arrow_withering_fire" );
      add_child( withering_fire.action );
    }

    auto dot = p->find_action( "black_arrow_dot" );
    add_child( dot );
  }

  void execute() override
  {
    black_arrow_base_t::execute();

    if ( p()->buffs.withering_fire->up() )
    {
      // Prefer targets without Black Arrow ticking.
      auto tl = target_list();
      range::erase_remove( tl, [ this ]( player_t* t ) { return t != target && td( t )->dots.black_arrow->is_ticking(); } );
      target_cache.is_valid = false;

      for ( int i = 1; i <= withering_fire.count; i++ )
      {
        int t = ( i + 1 ) % tl.size();
        make_event( sim, withering_fire.interval * i, [ this, tl, t ]() { withering_fire.action->execute_on_target( tl[ t ] ); } );
      }
    }

    p()->buffs.deathblow->expire();
    p()->trigger_natures_ally_3();
  }

  void impact( action_state_t* s ) override
  {
    black_arrow_base_t::impact( s );

    if ( debug_cast<state_t*>( s )->empowered_by_precise_shots )
    {
      p()->trigger_eagles_mark( s->target, p()->talents.sentinel.ok() );
    }
  }

  bool target_ready( player_t* candidate_target ) override
  {
    return black_arrow_base_t::target_ready( candidate_target ) || p()->buffs.deathblow->may_react();
  }
};

// Bleak Arrows (Dark Ranger)

struct bleak_arrows_t : public auto_shot_base_t
{
  bleak_arrows_t( hunter_t* p ) : auto_shot_base_t( "bleak_arrows", p, p->talents.bleak_arrows_spell ) {}
};

// Wailing Arrow (Dark Ranger) ========================================================

struct wailing_arrow_t final : public hunter_ranged_attack_t
{
  struct primary_t final : hunter_ranged_attack_t
  {
    primary_t( util::string_view n, hunter_t* p ) : hunter_ranged_attack_t( n, p, p->talents.wailing_arrow_damage )
    {
      background = dual = true;
      attack_power_mod.direct = data().effectN( 1 ).ap_coeff();
    }
  };

  struct cleave_t final : hunter_ranged_attack_t
  {
    cleave_t( util::string_view n, hunter_t* p ) : hunter_ranged_attack_t( n, p, p->talents.wailing_arrow_damage )
    {
      background = dual = true;
      attack_power_mod.direct = data().effectN( 2 ).ap_coeff();
      aoe = -1;

      // 2026-01-22: Wailing Arrow's cleave also hits the primary target.
      //target_filter_callback = secondary_targets_only();
    }
  };

  primary_t* primary = nullptr;
  cleave_t* cleave = nullptr;

  wailing_arrow_t( hunter_t* p, util::string_view options_str )
    : hunter_ranged_attack_t( "wailing_arrow", p, p->talents.wailing_arrow ),
      primary( p->get_background_action<primary_t>( "wailing_arrow_primary" ) ),
      cleave( p->get_background_action<cleave_t>( "wailing_arrow_cleave" ) )
  {
    parse_options( options_str );
    add_child( primary );
    add_child( cleave );
  }

  bool ready() override
  {
    // The bow's Wailing Arrow is an ordinary cooldown; only the Dark Ranger's needs its buff.
    return hunter_ranged_attack_t::ready() && ( p()->legacy_raeshalare || p()->buffs.wailing_arrow->check() );
  }

  void execute() override
  {
    hunter_ranged_attack_t::execute();

    if ( p()->legacy_raeshalare )
      return;

    p()->buffs.wailing_arrow->expire();

    p()->trigger_deathblow( true );
  }

  void impact( action_state_t* state ) override
  {
    hunter_ranged_attack_t::impact( state );

    primary->execute_on_target( state->target );
    cleave->execute_on_target( state->target );
  }
};

// Howl of the Pack Leader (Pack Leader)

struct boar_charge_t final : hunter_ranged_attack_t
{
  struct cleave_t final : hunter_ranged_attack_t
  {
    cleave_t( util::string_view n, hunter_t* p ) : hunter_ranged_attack_t( n, p, p->talents.howl_of_the_pack_leader_boar_charge_cleave )
    {
      background = dual = true;
      travel_speed = 50; // 2026-01-19: Not in spelldata, estimating based on log data.

      // 2026-02-12: Boar Charge's Cleave is softcapped when it should be capped to 8.
      const double cleave_targets = data().effectN( 2 ).base_value();
      aoe = p->bugs ? -1 : as<int>( cleave_targets );
      reduced_aoe_targets = cleave_targets;

      // TODO 31/1/25: currently hits primary target
      // 2026-01-19: still hits primary target
      // target_filter_callback = secondary_targets_only();
    }

    void impact( action_state_t* s ) override
    {
      hunter_ranged_attack_t::impact( s );

      p()->buffs.hogstrider->increment();
    }
  };

  cleave_t* cleave = nullptr;

  boar_charge_t( hunter_t* p ) : hunter_ranged_attack_t( "boar_charge", p, p->talents.howl_of_the_pack_leader_boar_charge_impact ), 
    cleave( p->get_background_action<cleave_t>( "boar_charge_cleave" ) )
  {
    background = dual = true;
    travel_speed = 50; // 2026-01-19: Not in spelldata, estimating based on log data.

    add_child( cleave );
  }

  void execute() override
  {
    hunter_ranged_attack_t::execute();

    cleave->execute_on_target( target );
  }

  void impact( action_state_t* s ) override
  {
    hunter_ranged_attack_t::impact( s );

    p()->buffs.hogstrider->increment();
  }
};

// Lunar Storm (Sentinel) ============================================================

struct lunar_storm_t : hunter_ranged_attack_t
{
  lunar_storm_t( hunter_t* p ) : hunter_ranged_attack_t( "lunar_storm", p, p->talents.lunar_storm_dmg )
  {
    background = dual = true;
    aoe = -1;
    reduced_aoe_targets = 8; // TEMP use spelldata when it exists
  }
};

// Stampede (Pack Leader) ============================================================

struct stampede_t : hunter_ranged_attack_t
{
  struct damage_t : public hunter_ranged_attack_t
  {
    damage_t( util::string_view n, hunter_t* p ) : hunter_ranged_attack_t( n, p, p->talents.stampede_dmg )
    {
      aoe = -1;
      background = dual = true;
    }
  };

  damage_t* damage;

  stampede_t( hunter_t* p ) : hunter_ranged_attack_t( "stampede", p, p->talents.stampede_trigger ),
    damage( p->get_background_action<damage_t>( "stampede_tick" ) )
  {
    background = dual = true;
    tick_zero = true;
  }

  void tick( dot_t* d ) override
  {
    hunter_ranged_attack_t::tick( d );

    // There's a gap of about 300ms between each successive damage event triggered by a tick, the first starting with a travel time of about 600ms.
    damage->min_travel_time = 0.6;
    damage->execute_on_target( d->target );
    
    damage->min_travel_time = 0.9;
    damage->execute_on_target( d->target );
    
    damage->min_travel_time = 1.2;
    damage->execute_on_target( d->target );
  }
};

// Let Fly (Marksmanship Midnight Season 1 4pc) ===============================

struct let_fly_t final : hunter_ranged_attack_t
{
  let_fly_t( hunter_t* p ) : hunter_ranged_attack_t( "let_fly", p, p->tier_set.mid_s1_mm_4pc_damage )
  {
    background = dual = true;
    aoe = -1;
  }
};

//==============================
// Beast Mastery attacks
//==============================

// Cobra Shot =================================================================

struct cobra_shot_base_t: public hunter_ranged_attack_t
{
  struct state_data_t
  {
    struct
    {
      bool active = false;
      int stacks = 0;
    } cobra_cleave;

    friend void sc_format_to( const state_data_t& data, fmt::format_context::iterator out )
    {
      fmt::format_to( out, "cobra_cleave.active={}, cobra_cleave.stacks={}", data.cobra_cleave.active, data.cobra_cleave.stacks );
    }
  };
  using state_t = hunter_action_state_t<state_data_t>;

  const timespan_t kill_command_reduction;
  const double serpentine_strikes_amount = p()->talents.serpentine_strikes_energize->effectN( 1 ).base_value();

  cobra_shot_base_t( hunter_t* p, util::string_view n, const spell_data_t* s ): 
    hunter_ranged_attack_t( n, p, s ),
    kill_command_reduction( -timespan_t::from_seconds( data().effectN( 3 ).base_value() ) )
  {
  }

  int n_targets() const override
  {
    int n = hunter_ranged_attack_t::n_targets();

    if ( p()->buffs.hogstrider->check() )
    {
      // 2026-07-24: Hogstrider Cobra Shots fire onto <stacks> additional targets, not <stacks> total targets.
      n += p()->buffs.hogstrider->stack() + 1;
    }

    return n;
  }

  void execute() override
  {
    hunter_ranged_attack_t::execute();

    if ( p() -> talents.killer_cobra.ok() && p() -> buffs.bestial_wrath -> check() )
    {
      p() -> cooldowns.kill_command -> reset( true );
      // BracketSim legacy (11 Nov 2026): Strength of the Pack (conduit 224) - "When Kill Command's cooldown is reset".
      p() -> buffs.legacy_strength_of_the_pack -> trigger();
    }
    
    if ( p()->talents.barbed_scales.ok() )
      p()->cooldowns.barbed_shot->adjust( -p()->talents.barbed_scales->effectN( 1 ).time_value() );

    p()->buffs.howl_of_the_pack_leader_cooldown->extend_duration( -p()->talents.dire_summons->effectN( 3 ).time_value() );

    p()->buffs.hogstrider->expire();

    p()->buffs.cobra_fang->expire();

    p()->trigger_natures_ally_3();
  }

  double composite_da_multiplier( const action_state_t* s ) const override
  {
    double m = hunter_ranged_attack_t::composite_da_multiplier( s );

    if ( p()->buffs.hogstrider->up() )
      m *= 1 + p()->talents.hogstrider_buff->effectN( 1 ).percent();

    auto custom_state = debug_cast<const state_t*>( s );
    if ( s->chain_target == 0 && p()->buffs.cobra_fang->check() && !custom_state->cobra_cleave.active )
    {
      m *= 1 + p()->tier_set.mid_s2_bm_4pc_buff->effectN( 2 ).percent() * custom_state->cobra_cleave.stacks;
    }

    return m;
  }

  void schedule_travel( action_state_t* s ) override
  {
    hunter_ranged_attack_t::schedule_travel( s );

    p() -> cooldowns.kill_command -> adjust( kill_command_reduction );
  }

  void impact( action_state_t* s ) override
  {
    hunter_ranged_attack_t::impact( s );

    auto custom_state = debug_cast<state_t*>( s );
    if ( s->chain_target == 0 && custom_state->cobra_cleave.active )
    {
      // 2026-07-11: It seems like Cobra Cleave's target multipliers replicate to other targets, unlike all other Beast Cleaves
      //             TODO fully confirm the above
      const double effectiveness = p()->tier_set.mid_s2_bm_4pc_buff->effectN( 1 ).percent() * custom_state->cobra_cleave.stacks;
      const double amount = s->result_total * effectiveness;

      p()->actions.cobra_cleave->execute_on_target( s->target, amount );
    }

    if ( s->result == RESULT_CRIT && p()->talents.serpentine_strikes.ok() ) 
      p()->resource_gain( RESOURCE_FOCUS, serpentine_strikes_amount, p()->gains.serpentine_strikes, this );
  }

  action_state_t* new_state() override
  {
    return new state_t( this, target );
  }

  void snapshot_internal( action_state_t* s, unsigned flags, result_amount_type rt ) override
  {
    debug_cast<state_t*>( s )->cobra_cleave.stacks = p()->buffs.cobra_fang->stack();
    debug_cast<state_t*>( s )->cobra_cleave.active = p()->buffs.cobra_fang->check() && p()->buffs.beast_cleave->check();

    hunter_ranged_attack_t::snapshot_internal( s, flags, rt );
  }
};

struct cobra_shot_t : public cobra_shot_base_t
{
  cobra_shot_t( hunter_t* p, util::string_view options_str ) : cobra_shot_base_t( p, "cobra_shot", p->talents.cobra_shot )
  {
    parse_options( options_str );
  }

  // BracketSim legacy compatibility: Flamewaker's Cobra Sting (7008) - "Cobra Shot has a $h% chance to make your next
  // Kill Command consume no Focus" (336822, 50%). 23 Nov 2026: rolled on the cast Cobra Shot as Shadowlands
  // (cobra_shot_t::execute there); the port had it on Barbed Shot.
  void execute() override
  {
    cobra_shot_base_t::execute();

    if ( p()->shadowlands_legacy.flamewakers_cobra_sting &&
         p()->rng().roll( p()->find_spell( 336822 )->proc_chance() ) )
      p()->buffs.legacy_flamewakers_cobra_sting->trigger();
  }
};

// Cobra Shot (Snakeskin Quiver)

struct cobra_shot_snakeskin_quiver_t : public cobra_shot_base_t
{
  cobra_shot_snakeskin_quiver_t( hunter_t* p ): cobra_shot_base_t( p, "cobra_shot_snakeskin_quiver", p->talents.cobra_shot_data )
  {
    background = dual = true;
    base_costs[ RESOURCE_FOCUS ] = 0;
  }
};

// Cobra Cleave (BM MID2 4pc) ================================================

struct cobra_cleave_t final : hunter_ranged_attack_t
{
  cobra_cleave_t( hunter_t* p ) : hunter_ranged_attack_t( "cobra_cleave", p, p->tier_set.mid_s2_bm_4pc_damage )
  {
    background = dual = true;
    aoe = -1;
    reduced_aoe_targets = data().effectN( 2 ).base_value();
    target_filter_callback = secondary_targets_only();
  }

  void init() override
  {
    hunter_ranged_attack_t::init();

    snapshot_flags |= STATE_TGT_MUL_DA;
  }
};

// Survival Season 3 damage effects ==========================================

struct twilight_rot_t final : hunter_ranged_attack_t
{
  twilight_rot_t( hunter_t* p )
    : hunter_ranged_attack_t( "twilight_rot", p, p->tier_set.mid_s3_sv_twilight_rot )
  {
    background = dual = true;
  }
};

struct twilight_nova_t final : hunter_ranged_attack_t
{
  twilight_nova_t( hunter_t* p )
    : hunter_ranged_attack_t( "twilight_nova", p, p->tier_set.mid_s3_sv_twilight_nova )
  {
    background = dual = true;
    aoe = data().max_targets();
    radius = data().effectN( 2 ).radius();
  }
};

// Barbed Shot ===============================================================

struct barbed_shot_base_t : public hunter_ranged_attack_t
{
  barbed_shot_base_t( hunter_t* p, util::string_view n, const spell_data_t* s ) : hunter_ranged_attack_t( n, p, s )
  {
    tick_zero = true;

    // Legacy Azerite: Feeding Frenzy
    base_td_adder += p->legacy_azerite.feeding_frenzy.value( 2 );

    // BracketSim legacy compatibility: the conduit Bloodletting (253). Two
    // effects, and only the FIRST is what the rank table's column holds:
    // effect 1 is a periodic damage modifier, effect 2 is a flat -1000 ms on
    // the recharge and is the same at every rank, read from the archived
    // 9.2.7 row for spell 341440 because Midnight does not ship it. Barbed
    // Shot is a dot with tick_zero, so base_td_multiplier is the damage half.
    if ( p->legacy_conduits.has( 253 ) )
    {
      base_td_multiplier *= 1.0 + p->legacy_conduits.percent( 253 );
      cooldown->duration -= timespan_t::from_seconds( 1.0 );
    }

    // BracketSim legacy compatibility: Qa'pla, Eredun War Order's damage half - Barbed Shot +10% direct and periodic
    // (336830 effects 2 and 3). Only its Kill Command reset was coded (23 Oct 2026).
    if ( p->shadowlands_legacy.qapla_eredun_war_order )
    {
      base_dd_multiplier *= 1.0 + p->find_spell( 336830 )->effectN( 2 ).percent();
      base_td_multiplier *= 1.0 + p->find_spell( 336830 )->effectN( 3 ).percent();
    }
  }

  void execute() override
  {
    hunter_ranged_attack_t::execute();

    p()->buffs.barbed_shot->trigger();

    // 23 Nov 2026: Flamewaker's Cobra Sting moved to Cobra Shot (cobra_shot_t::execute) - it rolled here on Barbed Shot.

    auto pet = p()->pets.main;
    if ( pet && p()->rng().roll( p()->talents.brutal_companion->effectN( 1 ).percent() ) )
      pet->actions.brutal_companion_ba->execute_on_target( target );

    p()->trigger_natures_ally_3();

    if ( p()->talents.pack_tactics )
      p()->resource_gain( RESOURCE_FOCUS, p()->talents.pack_tactics_energize->effectN( 1 ).base_value(), p()->gains.pack_tactics, this );
  }

  void tick( dot_t* d ) override
  {
    hunter_ranged_attack_t::tick( d );

    if ( p()->talents.master_handler->ok() )
      p()->cooldowns.kill_command->adjust( -p()->talents.master_handler->effectN( 1 ).time_value() );
  }

  double tick_time_pct_multiplier( const action_state_t* s ) const override
  {
    double tt = hunter_ranged_attack_t::tick_time_pct_multiplier( s );

    if ( p()->buffs.bloody_frenzy->up() )
      tt *= 1 + p()->talents.bloody_frenzy_buff->effectN( 1 ).percent();

    return tt;
  }
};

struct barbed_shot_t : public barbed_shot_base_t
{
  struct {
    double chance = 0;
  } deathblow;

  barbed_shot_t( hunter_t* p, util::string_view options_str )
    : barbed_shot_base_t( p, "barbed_shot", p->talents.barbed_shot )
  {
    parse_options( options_str );

    if ( p->talents.soul_drinker.ok() )
    {
      deathblow.chance = p->talents.soul_drinker->effectN( 2 ).percent();
    }
  }

  void execute() override
  {
    barbed_shot_base_t::execute();

    if ( p()->talents.war_orders.ok() )
      p()->cooldowns.kill_command->adjust( -p()->talents.war_orders->effectN( 3 ).time_value() );

    // BracketSim legacy compatibility: Qa'pla, Eredun War Order.
    if ( p()->shadowlands_legacy.qapla_eredun_war_order )
    {
      p()->cooldowns.kill_command->reset( true );
      // BracketSim legacy compatibility: Strength of the Pack (conduit 224) - a Kill Command reset.
      p()->buffs.legacy_strength_of_the_pack->trigger();
    }

    for ( auto pet : pets::active<pets::hunter_main_pet_base_t>( p()->pets.main, p()->pets.animal_companion, p()->pets.natures_ally_pet.active_pet() ) )
    {
      if ( p()->talents.stomp.ok() )
        pet->stable_pet_t::actions.stomp->execute_on_target( target );

      if ( p()->tier_set.mid_s2_bm_2pc.ok() )
        pet->stable_pet_t::actions.stomp_2pc->execute_on_target( target );
    }

    if ( p()->talents.soul_drinker.ok() )
    {
      if ( p()->rng().roll( deathblow.chance ) )
        p()->trigger_deathblow();
    }

    // BracketSim legacy compatibility: Dance of Death rolls off crit chance
    // when Barbed Shot is cast.
    if ( p()->legacy_azerite.dance_of_death.ok() &&
         rng().roll( p()->cache.attack_crit_chance() ) )
    {
      p()->buffs.dance_of_death->trigger();
    }
  }

  void impact( action_state_t* s ) override
  {
    barbed_shot_base_t::impact( s );

    if ( p()->tier_set.mid_s3_bm_2pc.ok() && s->action->result_is_hit( s->result ) &&
         p()->rppm.void_claws->trigger() )
    {
      p()->buffs.void_claws->trigger();
      p()->cooldowns.kill_command->reset( true );
    }
  }
};

// Laceration (Beast Mastery Talent) ==============================================

struct laceration_t : public residual_bleed_base_t
{
  laceration_t( hunter_t* p ) : residual_bleed_base_t( "laceration", p, p->talents.laceration_bleed )
  {
    // 2026-08-15: Due to scripting, Laceration is in Unnatural Causes' spell data but is not affected by it.
    if ( p->bugs )
    {
      affected_by.unnatural_causes.tick = as<uint8_t>( 0 );
    }
  }
};

//==============================
// Marksmanship attacks
//==============================

// Master Marksman ====================================================================

struct master_marksman_t : public residual_bleed_base_t
{
  master_marksman_t( hunter_t* p ) : residual_bleed_base_t( "master_marksman", p, p->talents.master_marksman_bleed ) {}
};

struct blood_fletching_damage_t : public hunter_ranged_attack_t
{
  blood_fletching_damage_t( hunter_t* p ) : hunter_ranged_attack_t( "blood_fletching", p, p->talents.blood_fletching_damage )
  {
    background = dual = true;
    // Bleed damage ignores armor, but the spell is modeled as direct School Damage rather than Periodic Damage, so it does not pick up ignores_armor from the spell data.
    ignores_armor = true;
  }
};

// Multi-Shot =================================================================

struct multishot_t: public hunter_ranged_attack_t
{
  // Legacy Azerite: Rapid Reload
  struct legacy_rapid_reload_t : public hunter_ranged_attack_t
  {
    legacy_rapid_reload_t( util::string_view n, hunter_t* p ) :
      hunter_ranged_attack_t( n, p, p->find_spell( 278565 ) )
    {
      background = true;
      aoe = -1;
      base_dd_min = base_dd_max = p->legacy_azerite.rapid_reload.value( 1 );
    }
  };

  struct
  {
    legacy_rapid_reload_t* action = nullptr;
    int min_targets = std::numeric_limits<int>::max();
    timespan_t reduction = 0_ms;
  } legacy_rapid_reload;

  struct state_data_t
  {
    bool empowered_by_precise_shots = false;

    friend void sc_format_to( const state_data_t& data, fmt::format_context::iterator out )
    {
      fmt::format_to( out, "empowered_by_precise_shots={}", data.empowered_by_precise_shots );
    }
  };
  using state_t = hunter_action_state_t<state_data_t>;

  multishot_t( hunter_t* p, util::string_view options_str ) : hunter_ranged_attack_t( "multishot", p, p->specs.multishot )
  {
    parse_options( options_str );

    aoe = -1;
    reduced_aoe_targets = p -> find_spell( 2643 ) -> effectN( 1 ).base_value();

    // Legacy Azerite: Rapid Reload
    if ( p->legacy_azerite.rapid_reload.ok() )
    {
      legacy_rapid_reload.action = p->get_background_action<legacy_rapid_reload_t>( "legacy_rapid_reload" );
      legacy_rapid_reload.min_targets =
          as<int>( p->legacy_azerite.rapid_reload.spell()->effectN( 2 ).base_value() );
      legacy_rapid_reload.reduction =
          timespan_t::from_seconds( p->legacy_azerite.rapid_reload.spell()->effectN( 3 ).base_value() );
      add_child( legacy_rapid_reload.action );
    }
  }

  void execute() override
  {
    hunter_ranged_attack_t::execute();

    p()->consume_precise_shots();

    // Delay this since secondary Aimed Shots can cleave with a Trick Shots from Volley, but will not be affected by a Trick Shots 
    // from a queued Multi-Shot that might be executed before they are since they are delayed 10 ms.
    if ( ( p() -> talents.trick_shots.ok() && num_targets_hit >= p() -> talents.trick_shots -> effectN( 2 ).base_value() ) )
      make_event( p()->sim, 10_ms, [ this ]() {
        p()->buffs.trick_shots->trigger();
      } );

    // Legacy Azerite: Rapid Reload pays out on a wide Multi-Shot. Its second
    // half shortened Aspect of the Wild, which no longer exists in Midnight, so
    // only the damage is modelled.
    if ( legacy_rapid_reload.action && num_targets_hit > legacy_rapid_reload.min_targets )
    {
      legacy_rapid_reload.action->execute_on_target( target );
    }
  }

  void schedule_travel( action_state_t* s ) override
  {
    hunter_ranged_attack_t::schedule_travel( s );
  }

  void impact( action_state_t* s ) override
  {
    hunter_ranged_attack_t::impact( s );

    if ( debug_cast<state_t*>( s )->empowered_by_precise_shots )
    {
      // Multi-Shot only ever seems to trigger Spotter's Mark on the primary target
      if ( s->chain_target == 0 )
        p()->trigger_eagles_mark( s->target, p()->talents.sentinel.ok() );

      if ( p()->tier_set.mid_s1_mm_4pc.ok() && p()->rppm.let_fly->trigger() )
        make_event( sim, 300_ms, [ this ]() { p()->actions.let_fly->execute_on_target( target ); } );
    }
  }

  double composite_da_multiplier( const action_state_t* s ) const override
  {
    double m = hunter_ranged_attack_t::composite_da_multiplier( s );

    m *= 1 + p()->buffs.precise_shots->check_stack_value();

    return m;
  }

  double composite_target_multiplier( player_t* target ) const override
  {
    double m = hunter_ranged_attack_t::composite_target_multiplier( target );

    return m;
  }

  double cost_pct_multiplier() const override
  {
    double c = hunter_ranged_attack_t::cost_pct_multiplier();

    if ( p()->buffs.precise_shots->check() )
      c *= 1 + p()->talents.precise_shots_buff->effectN( 3 ).percent();

    return c;
  }

  double composite_crit_chance() const override
  {
    double cc = hunter_ranged_attack_t::composite_crit_chance();

    if ( p()->talents.critical_precision.ok() && p()->buffs.precise_shots->up() )
    {
      cc += p()->talents.critical_precision->effectN( 1 ).percent();
    }

    return cc;
  }

  action_state_t* new_state() override
  {
    return new state_t( this, target );
  }

  void snapshot_internal( action_state_t* s, unsigned flags, result_amount_type rt ) override
  {
    hunter_ranged_attack_t::snapshot_internal( s, flags, rt );

    debug_cast<state_t*>( s )->empowered_by_precise_shots = p()->buffs.precise_shots->up();
  }
};

// Aimed Shot =========================================================================

// BracketSim legacy compatibility: Serpent Sting for Serpentstalker's Trickery (Shadowlands 271788) ============
struct legacy_serpent_sting_t : public hunter_spell_t
{
  legacy_serpent_sting_t( hunter_t* p ) : hunter_spell_t( "serpent_sting", p )
  {
    background = true;
    school = SCHOOL_NATURE;
    attack_power_mod.direct = 0.165;
    attack_power_mod.tick = 0.165;
    dot_duration = 18_s;
    base_tick_time = 3_s;
    hasted_ticks = true;
    may_crit = tick_may_crit = true;
    dot_behavior = DOT_REFRESH_PANDEMIC;
  }
};

struct aimed_shot_base_t : public hunter_ranged_attack_t
{
  struct state_data_t
  {
    bool expires_marks = false;
    bool replaced_by_void_shot = false;

    friend void sc_format_to( const state_data_t& data, fmt::format_context::iterator out )
    {
      fmt::format_to( out, "expires_marks={}, replaced_by_void_shot={}", data.expires_marks,
                      data.replaced_by_void_shot );
    }
  };
  using state_t = hunter_action_state_t<state_data_t>;

  const int trick_shots_targets;

  aimed_shot_base_t( util::string_view n, hunter_t* p, spell_data_ptr_t s ) :
    hunter_ranged_attack_t( n, p, s ),
    trick_shots_targets( as<int>( p->talents.trick_shots_data->effectN( 1 ).base_value() ) )
  {
    radius = 8;
    // BracketSim legacy compatibility: Deadly Chain adds to the Trick Shots
    // cleave share, exactly as it did in Shadowlands.
    base_aoe_multiplier = p->talents.trick_shots_data->effectN( 4 ).percent() +
                          p->legacy_conduits.percent( 192 );
  }

  action_state_t* new_state() override
  {
    return new state_t( this, target );
  }

  double action_multiplier() const override
  {
    double am = hunter_ranged_attack_t::action_multiplier();

    return am;
  }

  double composite_da_multiplier( const action_state_t* s ) const override
  {
    double m = hunter_ranged_attack_t::composite_da_multiplier( s );

    m *= 1 + p()->buffs.bulletstorm->value();

    return m;
  }

  double composite_target_da_multiplier( player_t* t ) const override
  {
    double m = hunter_ranged_attack_t::composite_target_da_multiplier( t );

    m *= 1 + td( t )->debuffs.spotters_mark->check_value();

    return m;
  }

  double composite_target_crit_chance( player_t* target ) const override
  {
    double c = hunter_ranged_attack_t::composite_target_crit_chance( target );

    // 2026-10-14: Arcane Talons causes the Spotters Mark debuff to also increase the crit chance of Aimed Shots until it is consumed by a Rapid Fire.
    // The regular spotters mark is also affected by Arcane Talons, but since it gets replaced by Sentinels Mark which is not affected by this bug we don't implement it.
    if ( p()->bugs && p()->talents.arcane_talons.ok() && td( target )->debuffs.spotters_mark_rapid_fire->check() )
      c += p()->talents.arcane_talons->effectN( 2 ).percent();

    return c;
  }

  void execute() override
  {
    if ( is_aoe() )
      target_cache.is_valid = false;

    hunter_ranged_attack_t::execute();

    // Legacy Azerite: Surging Shots can reset Rapid Fire off an Aimed Shot.
    if ( p()->legacy_azerite.surging_shots.ok() &&
         rng().roll( p()->legacy_azerite.surging_shots.spell_ref().effectN( 1 ).percent() ) )
    {
      p()->cooldowns.rapid_fire->reset( true );
    }
  }

  int n_targets() const override
  {
    if ( p()->buffs.trick_shots->check() )
      return 1 + trick_shots_targets;

    return hunter_ranged_attack_t::n_targets();
  }

  std::vector<player_t*>& target_list() const override
  {
    // no need to shuffle every time something just fetches the list
    bool was_valid = target_cache.is_valid;

    auto& tl = hunter_ranged_attack_t::target_list();

    if ( !was_valid && is_aoe() && as<int>( tl.size() ) > n_targets() )
    {
      // always hit the target, then randomize bounces
      auto start_it = tl.begin() + ( tl[ 0 ] == target ? 1 : 0 );
      rng().shuffle( start_it, tl.end() );

      if ( sim->debug )
      {
        sim->print_debug( "{} shuffled targets for {}", *player, *this );
        for ( size_t i = 0; i < tl.size(); i++ )
        {
          sim->print_debug( "[{}, {} (id={})]", i, *tl[ i ], tl[ i ]->actor_index );
        }
      }
    }

    return tl;
  }

  // Legacy Azerite: Steady Aim, consumed on impact below.
  double bonus_da( const action_state_t* s ) const override
  {
    double b = hunter_ranged_attack_t::bonus_da( s );

    if ( p()->legacy_azerite.steady_aim.ok() )
      b += td( s->target )->debuffs.legacy_steady_aim->stack_value();

    return b;
  }

  void impact( action_state_t* s ) override
  {
    if ( debug_cast<state_t*>( s )->replaced_by_void_shot )
      return;

    hunter_ranged_attack_t::impact( s );

    // Legacy Azerite: Steady Aim is spent by Aimed Shot.
    if ( p()->legacy_azerite.steady_aim.ok() )
      td( s->target )->debuffs.legacy_steady_aim->expire();

    hunter_td_t* target_data = td( s->target );

    if ( p()->talents.blood_fletching.ok() && s->result == RESULT_CRIT )
    {
      // The bleed is only proc'd by damage dealt after the debuff is applied, so the Aimed Shot crit that 
      // applies it does not trigger it. The dbc proc callback resolves once impact has fully executed, 
      //so applying the debuff on a delay puts the potential proc after the applying Aimed Shot crit has resolved.
      make_event( sim, 1_ms, [ this, t = s->target ]() {
        if ( !t->is_sleeping() )
          td( t )->debuffs.blood_fletching->trigger();
      } );
    }

    if ( target_data->debuffs.spotters_mark->check() || target_data->debuffs.sentinels_mark->check() )
    {
      if ( !p()->bugs || debug_cast<state_t*>( s )->expires_marks )
      {
        target_data->debuffs.spotters_mark->expire();
        target_data->debuffs.sentinels_mark->expire();
        p()->trigger_lunar_storm( s->target );
      }
    }
  }
};

// Void Shot (Marksmanship MID3 2pc) =========================================

struct void_shot_t final : public aimed_shot_base_t
{
  void_shot_t( hunter_t* p )
    : aimed_shot_base_t( "void_shot", p, p->tier_set.mid_s3_mm_void_shot )
  {
    background = dual = true;
    base_costs[ RESOURCE_FOCUS ] = 0;
    cooldown->duration = 0_ms;
    trigger_gcd = 0_ms;
  }

  void snapshot_internal( action_state_t* s, unsigned flags, result_amount_type rt ) override
  {
    aimed_shot_base_t::snapshot_internal( s, flags, rt );

    debug_cast<state_t*>( s )->expires_marks = td( target )->debuffs.spotters_mark->check() ||
                                               td( target )->debuffs.sentinels_mark->check();
  }
};

struct aimed_shot_t : public aimed_shot_base_t
{
  struct aimed_shot_aspect_of_the_hydra_t : aimed_shot_base_t
  {
    aimed_shot_aspect_of_the_hydra_t( util::string_view n, hunter_t* p ) : aimed_shot_base_t( n, p, p->talents.aimed_shot )
    {
      background = dual = true;
      base_costs[ RESOURCE_FOCUS ] = 0;
      base_multiplier *= p->talents.aspect_of_the_hydra->effectN( 1 ).percent();
    }

    void snapshot_internal( action_state_t* s, unsigned flags, result_amount_type rt ) override
    {
      aimed_shot_base_t::snapshot_internal( s, flags, rt );

      // Hydra Aimed Shot always consumes Spotter's Mark normally
      debug_cast<state_t*>( s )->expires_marks = true;
    }

    void execute() override
    {
      aimed_shot_base_t::execute();

      // Consumes Lock and Load without a benefit
      if ( p()->buffs.lock_and_load->check() )
      {
        p()->buffs.lock_and_load->decrement();
      }
    }
  };

  struct {
    double chance = 0;
    proc_t* proc;
  } surging_shots;

  struct {
    double chance = 0; 
  } deathblow;

  aimed_shot_aspect_of_the_hydra_t* aspect_of_the_hydra = nullptr;
  void_shot_t* void_shot = nullptr;
  player_t* hydra_target = nullptr;
  bool lock_and_loaded = false;

  aimed_shot_t( hunter_t* p, util::string_view options_str ) : 
    aimed_shot_base_t( "aimed_shot", p, p->talents.aimed_shot )
  {
    parse_options( options_str );

    if ( p->talents.aspect_of_the_hydra.ok() )
    {
      aspect_of_the_hydra = p->get_background_action<aimed_shot_aspect_of_the_hydra_t>( "aimed_shot_aspect_of_the_hydra" );
      add_child( aspect_of_the_hydra );
    }

    if ( p->tier_set.mid_s3_mm_2pc.ok() )
    {
      void_shot = static_cast<void_shot_t*>( p->actions.void_shot );
      add_child( void_shot );
    }

    if ( p->talents.surging_shots.ok() )
    {
      surging_shots.chance = p->talents.surging_shots->effectN( 3 ).percent();
      surging_shots.proc = p->get_proc( "Surging Shots Rapid Fire reset" );
    }

    if ( p->talents.deathblow.ok() )
      deathblow.chance = p->talents.deathblow->effectN( 1 ).percent();
  }

  void snapshot_internal( action_state_t* s, unsigned flags, result_amount_type rt ) override
  {
    aimed_shot_base_t::snapshot_internal( s, flags, rt );

    // 2026-08-14: Aimed Shot hits and bounces can only expire Spotter's Marks if the primary
    //             target had Spotter's Mark up.
    //       Note: Using action_t::target as the primary target.
    debug_cast<state_t*>( s )->expires_marks = td( target )->debuffs.spotters_mark->check() ||
                                               td( target )->debuffs.sentinels_mark->check();
    debug_cast<state_t*>( s )->replaced_by_void_shot =
      lock_and_loaded && p()->tier_set.mid_s3_mm_2pc.ok();
  }

  double cost() const override
  {
    const bool casting = p() -> executing && p() -> executing == this;
    if ( casting ? lock_and_loaded : p() -> buffs.lock_and_load -> check() )
      return 0;
    if ( casting ? legacy_vigil : p()->buffs.legacy_secrets_of_the_unblinking_vigil->check() )
      return 0;

    return aimed_shot_base_t::cost();
  }

  double composite_da_multiplier( const action_state_t* s ) const override
  {
    if ( lock_and_loaded && p()->tier_set.mid_s3_mm_2pc.ok() )
      return 0;

    return aimed_shot_base_t::composite_da_multiplier( s );
  }

  double cost_pct_multiplier() const override
  {
    double c = aimed_shot_base_t::cost_pct_multiplier();

    if ( p()->buffs.trueshot->check() )
      c *= 1 - p()->talents.tensile_bowstring->effectN( 2 ).percent();

    return c;
  }

  double execute_time_pct_multiplier() const override
  {
    if ( p() -> buffs.lock_and_load -> check() )
      return 0;

    auto et = aimed_shot_base_t::execute_time_pct_multiplier();

    if ( p()->buffs.trueshot->check() )
      et *= 1 - p()->talents.tensile_bowstring->effectN( 1 ).percent();

    return et;
  }
  
  void schedule_execute( action_state_t* s ) override
  {
    lock_and_loaded = p() -> buffs.lock_and_load -> up();
    legacy_vigil = p()->buffs.legacy_secrets_of_the_unblinking_vigil->up();

    aimed_shot_base_t::schedule_execute( s );
  }

  // BracketSim legacy (12 Nov 2026): Secrets of the Unblinking Vigil (7014) - "...and cause your next Aimed Shot to not
  // consume any Focus" (336892 effect 1). Only the charge refund was read before.
  bool legacy_vigil = false;

  void execute() override
  {
    const bool replaced_by_void_shot = lock_and_loaded && p()->tier_set.mid_s3_mm_2pc.ok();
    action_t* previous_execute_action = execute_action;
    const bool previous_callbacks = callbacks;
    const bool previous_may_miss = may_miss;
    const bool previous_may_crit = may_crit;

    if ( replaced_by_void_shot )
    {
      // Keep Aimed Shot as the foreground action so its instant/free Lock and Load
      // cast and cooldown are handled normally. Its zero-damage state dispatches
      // the actual hit through the Void Shot background action instead.
      execute_action = void_shot;
      callbacks = false;
      may_miss = false;
      may_crit = false;
    }

    hydra_target = p()->get_hydra_target( target );

    aimed_shot_base_t::execute();

    if ( replaced_by_void_shot )
    {
      execute_action = previous_execute_action;
      callbacks = previous_callbacks;
      may_miss = previous_may_miss;
      may_crit = previous_may_crit;

      p()->buffs.shadow_hunter->trigger();

      if ( p()->tier_set.mid_s3_mm_4pc.ok() )
        p()->trigger_deathblow();
    }

    if ( legacy_vigil && !lock_and_loaded )
      p()->buffs.legacy_secrets_of_the_unblinking_vigil->expire();

    // BracketSim legacy compatibility: Serpentstalker's Trickery (7013).
    if ( p()->actions.legacy_serpent_sting )
      p()->actions.legacy_serpent_sting->execute_on_target( target );

    if ( rng().roll( surging_shots.chance ) )
    {
      surging_shots.proc->occur();
      p()->cooldowns.rapid_fire->reset( true );
      p()->buffs.focus_fire->trigger();
    }

    // BracketSim legacy compatibility: Surging Shots' own reset, a SECOND and
    // independent roll from the modern talent's above. "Aimed Shot has a 15%
    // chance to reset the cooldown of Rapid Fire", read off the runeforge's own
    // proc chance. The two never coexisted in game, so letting both apply is
    // correct as well as simpler - the same call the conduits made when several
    // of them later became talents of the same name.
    if ( p()->shadowlands_legacy.surging_shots &&
         rng().roll( p()->find_spell( 336867 )->proc_chance() ) )
    {
      p()->cooldowns.rapid_fire->reset( true );
    }
    
    p()->buffs.trick_shots->up(); // Benefit tracking
    p()->consume_trick_shots();

    int precise_shot_stacks = 1;
    
    p()->buffs.precise_shots->increment( precise_shot_stacks );

    // 2026-07-12: In my testing I have not seen Aimed Shot consume Death Bringer and then re-trigger it
    //             TODO confirm if this is possible
    if ( p()->buffs.death_bringer->up() )
    {
      p()->buffs.death_bringer->expire();
      p()->trigger_deathblow( true );
    }
    else if ( rng().roll( deathblow.chance ) )
    {
      p()->buffs.death_bringer->trigger();
    }
      
    if ( aspect_of_the_hydra && hydra_target )
    {
      aspect_of_the_hydra->execute_on_target( hydra_target );
    }

    if ( p()->talents.pact_of_the_hollow.ok() )
      for ( auto pet : p()->pets.dark_minion.active_pets() )
        pet->actions.blighted_arrow->execute();

    if ( lock_and_loaded )
    {
      p()->buffs.lock_and_load->decrement();
    }
    lock_and_loaded = false;

    p()->buffs.bulletstorm->decrement();
  }

  double recharge_rate_multiplier( const cooldown_t& cd ) const override
  {
    double m = aimed_shot_base_t::recharge_rate_multiplier( cd );

    if ( p() -> buffs.trueshot -> check() )
      m /= 1 + p() -> talents.trueshot -> effectN( 2 ).percent();

    if ( p()->buffs.shadow_hunter->up() )
      m /= 1 + p()->tier_set.mid_s3_mm_shadow_hunter->effectN( 1 ).percent();

    return m;
  }

  bool usable_moving() const override
  {
    return false;
  }
};

// Rapid Fire =========================================================================

struct rapid_fire_t: public hunter_ranged_attack_t
{
  struct rapid_fire_tick_t : public hunter_ranged_attack_t
  {
    const int trick_shots_targets;

    sanctified_armaments_t* sanctified_armaments = nullptr;

    rapid_fire_t* channel = nullptr;

    rapid_fire_tick_t( util::string_view n, hunter_t* p )
      : hunter_ranged_attack_t( n, p, p->talents.rapid_fire_tick ),
        trick_shots_targets( as<int>( p->talents.trick_shots_data->effectN( 3 ).base_value() ) )
    {
      background = dual = true;
      direct_tick = true;
      radius = 8;
      // BracketSim legacy compatibility: Deadly Chain.
      base_aoe_multiplier = p->talents.trick_shots_data->effectN( 5 ).percent() +
                            p->legacy_conduits.percent( 192 );

      // BracketSim legacy compatibility: Surging Shots (7012). "Rapid Fire deals
      // 35% additional damage" - effects 1 and 2 of 336867, whose whitelist
      // names Rapid Fire (257045 and 460496), so the aura applies both the
      // direct and the periodic half without either being written here.
      //
      // The flag was DETECTED AND NEVER READ. Note the name is shared three
      // ways in this module - the modern talent talents.surging_shots and the
      // azerite trait legacy_azerite.surging_shots are both implemented, and
      // the runeforge was the one doing nothing.
      // This build has no apply_affecting_aura - the engine moved to the
      // parse_effects framework - so the percentage is read off the effect and
      // applied directly, the way every other percentage in this port is.
      // rapid_fire_tick is direct_tick, so effect 1 is the one that applies.
      if ( p->shadowlands_legacy.surging_shots )
        base_dd_multiplier *= 1.0 + p->find_spell( 336867 )->effectN( 1 ).percent();

      // energize
      parse_effect_data( p->talents.rapid_fire_energize->effectN( 1 ) );

      if ( p->talents.sanctified_armaments.ok() )
        sanctified_armaments = p->get_background_action<sanctified_armaments_t>( "sanctified_armaments" );

      // Legacy Azerite
      base_dd_adder += p->legacy_azerite.focused_fire.value( 2 );
      if ( p->legacy_azerite.focused_fire.ok() )
      {
        auto trigger_ = p->legacy_azerite.focused_fire.spell()->effectN( 1 ).trigger();
        legacy_focused_fire.chance = trigger_->proc_chance();
        legacy_focused_fire.amount = trigger_->effectN( 1 ).trigger()->effectN( 1 ).base_value();
        legacy_focused_fire.gain   = p->get_gain( "Focused Fire (Azerite)" );
      }

      if ( p->legacy_azerite.surging_shots.ok() )
      {
        // The multipliers here were fitted in Battle for Azeroth; the tooltip is wrong.
        base_dd_adder += p->legacy_azerite.surging_shots.value( 2 ) * 0.5;
      }
    }

    // Legacy Azerite: Focused Fire refunds Focus at random on a tick.
    struct
    {
      double chance = 0.0;
      double amount = 0.0;
      gain_t* gain  = nullptr;
    } legacy_focused_fire;

    int n_targets() const override
    {
      if ( p()->buffs.trick_shots->check() )
        return 1 + trick_shots_targets;

      return hunter_ranged_attack_t::n_targets();
    }

    std::vector<player_t*>& target_list() const override
    {
      // no need to shuffle every time something just fetches the list
      bool was_valid = target_cache.is_valid;

      auto& tl = hunter_ranged_attack_t::target_list();

      if ( !was_valid && is_aoe() && as<int>( tl.size() ) > n_targets() )
      {
        // always hit the target, then randomize bounces
        auto start_it = tl.begin() + ( tl[ 0 ] == target ? 1 : 0 );
        rng().shuffle( start_it, tl.end() );

        if ( sim->debug )
        {
          sim->print_debug( "{} shuffled targets for {}", *player, *this );
          for ( size_t i = 0; i < tl.size(); i++ )
          {
            sim->print_debug( "[{}, {} (id={})]", i, *tl[ i ], tl[ i ]->actor_index );
          }
        }
      }

      return tl;
    }

    void execute() override
    {
      if ( is_aoe() )
        target_cache.is_valid = false;

      hunter_ranged_attack_t::execute();

      // BracketSim legacy compatibility: Brutal Projectiles. The first tick of
      // a channel spends the armed buff and starts the hidden stack; every tick
      // after that keeps stacking it.
      if ( p()->legacy_conduits.has( 189 ) )
      {
        if ( p()->buffs.legacy_brutal_projectiles->check() )
        {
          p()->buffs.legacy_brutal_projectiles_hidden->trigger();
          p()->buffs.legacy_brutal_projectiles->expire();
        }
        else if ( p()->buffs.legacy_brutal_projectiles_hidden->check() )
        {
          p()->buffs.legacy_brutal_projectiles_hidden->trigger();
        }
      }

      p()->buffs.trick_shots->up(); // Benefit tracking

      if ( p()->talents.take_aim_1.ok() )
        p()->cooldowns.aimed_shot->adjust( -p()->talents.take_aim_1->effectN( 2 ).time_value() );

      // Legacy Azerite: Focused Fire
      if ( legacy_focused_fire.gain && rng().roll( legacy_focused_fire.chance ) )
        p()->resource_gain( RESOURCE_FOCUS, legacy_focused_fire.amount, legacy_focused_fire.gain, this );
    }

    void snapshot_internal( action_state_t* s, unsigned flags, result_amount_type rt ) override
    {
      if ( td( s->target )->debuffs.spotters_mark_rapid_fire->check() )
      {
        td( s->target )->debuffs.spotters_mark_rapid_fire->expire();
        if ( channel )
        {
          channel->marked_targets.push_back( s->target );
        }
      }

      hunter_ranged_attack_t::snapshot_internal( s, flags, rt );
    }

    void impact( action_state_t* state ) override
    {
      hunter_ranged_attack_t::impact( state );

      if ( sanctified_armaments )
      {
        double amount = state->result_amount * p()->talents.sanctified_armaments->effectN( 1 ).percent();
        residual_action::trigger( sanctified_armaments, state->target, amount );
      }
    }

    double composite_da_multiplier( const action_state_t* s ) const override
    {
      double m = hunter_ranged_attack_t::composite_da_multiplier( s );

      if ( p()->buffs.focus_fire->up() )
        m *= 1 + p()->talents.focus_fire_buff->effectN( 1 ).percent();

      // BracketSim legacy compatibility: Brutal Projectiles.
      m *= 1 + p()->buffs.legacy_brutal_projectiles_hidden->check_stack_value();

      return m;
    }

    double composite_target_da_multiplier( player_t* t ) const override
    {
      double m = hunter_ranged_attack_t::composite_target_da_multiplier( t );

      if ( channel && range::find( channel->marked_targets, t ) != channel->marked_targets.end() )
      {
        m *= 1 + p()->talents.spotters_mark_rapid_fire_debuff->effectN( 1 ).percent();
      }

      return m;
    }
  };

  struct rapid_fire_tick_aspect_of_the_hydra_t : public rapid_fire_tick_t
  {
    rapid_fire_tick_aspect_of_the_hydra_t( util::string_view n, hunter_t* p ) : rapid_fire_tick_t( n, p )
    {
      base_multiplier *= p->talents.aspect_of_the_hydra->effectN( 1 ).percent();
    }
  };

  rapid_fire_tick_t* damage;
  rapid_fire_tick_aspect_of_the_hydra_t* aspect_of_the_hydra = nullptr;
  int base_num_ticks;

  struct {
    double chance = 0; 
  } deathblow;

  player_t* hydra_target = nullptr;

  std::vector<player_t*> marked_targets;

  rapid_fire_t( hunter_t* p, util::string_view options_str ) : hunter_ranged_attack_t( "rapid_fire", p, p -> talents.rapid_fire ),
    damage( p -> get_background_action<rapid_fire_tick_t>( "rapid_fire_tick" ) ),
    base_num_ticks( as<int>( data().effectN( 1 ).base_value() ) )
  {
    parse_options( options_str );

    may_miss = may_crit = false;
    channeled = true;

    if ( p->talents.deathblow.ok() )
      deathblow.chance = p->talents.deathblow->effectN( 2 ).percent();

    if ( p->talents.aspect_of_the_hydra.ok() )
    {
      aspect_of_the_hydra = p->get_background_action<rapid_fire_tick_aspect_of_the_hydra_t>( "rapid_fire_tick_aspect_of_the_hydra" );
      add_child( aspect_of_the_hydra );
    }
  }

  void init() override
  {
    hunter_ranged_attack_t::init();

    damage -> gain = gain;
    damage -> stats = stats;
    stats -> action_list.push_back( damage );
  }

  bool ready() override
  {
    return hunter_ranged_attack_t::ready() && cooldown->reset_react <= sim->current_time();
  }

  void execute() override
  {
    hydra_target = p()->get_hydra_target( target );
    marked_targets.clear();

    if ( p()->talents.no_scope.ok() )
    {
      p()->buffs.precise_shots->trigger();
    }

    hunter_ranged_attack_t::execute();

    if ( p()->talents.bulletstorm.ok() )
    {
      p()->buffs.bulletstorm->trigger( p()->talents.bulletstorm_buff->max_stacks() );
    }

    if ( rng().roll( deathblow.chance ) )
      p()->trigger_deathblow();

    if ( rng().roll( p()->talents.windrunner_quiver->effectN( 2 ).percent() ) )
    {
      p()->buffs.lock_and_load->trigger();
      p()->procs.windrunner_quiver->occur();
    }
  }

  void tick( dot_t* d ) override
  {
    hunter_ranged_attack_t::tick( d );

    damage->channel = this;
    damage->execute_on_target( d->target );

    if ( aspect_of_the_hydra && hydra_target )
    {
      aspect_of_the_hydra->channel = this;
      aspect_of_the_hydra->execute_on_target( hydra_target );
    }
  }

  void last_tick( dot_t* d ) override
  {
    hunter_ranged_attack_t::last_tick( d );

    p()->consume_trick_shots();
    p()->buffs.focus_fire->expire();

    // BracketSim legacy compatibility: Brutal Projectiles ramps WITHIN a
    // channel and resets at the end of it. Without this the hidden stack never
    // expired and Rapid Fire measured +104% instead of the ramp it is.
    p()->buffs.legacy_brutal_projectiles_hidden->expire();

    // BracketSim legacy compatibility: In The Rhythm only pays out after a full
    // uninterrupted Rapid Fire channel.
    if ( p()->legacy_azerite.in_the_rhythm.ok() && d->current_tick >= d->num_ticks() )
      p()->buffs.in_the_rhythm->trigger();
  }

  timespan_t composite_dot_duration( const action_state_t* s ) const override
  {
    // substract 1 here because RF has a tick at zero
    double num_ticks = base_num_ticks - 1;

    timespan_t base_duration = num_ticks * tick_time( s );
    
    return base_duration; 
  }

  double energize_cast_regen( const action_state_t* ) const override
  {
    return base_num_ticks * damage -> composite_energize_amount( nullptr );
  }

  double recharge_rate_multiplier( const cooldown_t& cd ) const override
  {
    double m = hunter_ranged_attack_t::recharge_rate_multiplier( cd );

    if ( p() -> buffs.trueshot -> check() )
      m /= 1 + p() -> talents.trueshot -> effectN( 1 ).percent();

    if ( p()->buffs.shadow_hunter->up() )
      m /= 1 + p()->tier_set.mid_s3_mm_shadow_hunter->effectN( 2 ).percent();

    return m;
  }
};

// Explosive Shot ============================================================

struct explosive_shot_base_t : public hunter_ranged_attack_t
{
  struct cleave_t final : hunter_ranged_attack_t
  {
    cleave_t( util::string_view n, hunter_t* p ) : hunter_ranged_attack_t( n, p, p->talents.explosive_shot_cleave )
    {
      aoe = -1;
      target_filter_callback = secondary_targets_only();

      // 2026-17-07: Salvo can trigger this action without the base (212431) being talented, so grab it here unconditionally.
      reduced_aoe_targets = p->find_spell( 212431 )->effectN( 2 ).base_value();
    }
  };

  cleave_t* cleave = nullptr;

  explosive_shot_base_t( util::string_view n, hunter_t* p, const spell_data_t* s ) : hunter_ranged_attack_t( n, p, s )
  {
    // BracketSim legacy compatibility: Bag of Munitions gives a Beast Mastery or
    // Marksmanship hunter an Explosive Shot, and the cleave spell only resolves
    // for Survival, so it is created only when its own spell data is there.
    if ( p->talents.explosive_shot_cleave->ok() )
      cleave = p->get_background_action<cleave_t>( "explosive_shot_cleave" );
  }

  void tick( dot_t* dot )
  {
    hunter_ranged_attack_t::tick( dot );

    double amount = dot->state->result_amount;
    amount *= 1.0 - data().effectN( 3 ).percent();

    if ( cleave )
      cleave->execute_on_target( dot->target, amount );

    if ( p()->tier_set.mid_s2_mm_4pc.ok() )
    {
      auto reduction = -p()->tier_set.mid_s2_mm_4pc->effectN( 2 ).time_value();
      p()->cooldowns.aimed_shot->adjust( reduction );
      p()->cooldowns.rapid_fire->adjust( reduction );
    }
  }
};

struct explosive_shot_background_t final : public explosive_shot_base_t
{
  // 2026-07-17: Passing find_spell() to the constructor as no background versions of Explosive Shot currently require the talent.
  explosive_shot_background_t( util::string_view n, hunter_t* p ) : explosive_shot_base_t( n, p, p->find_spell( 212431 ) )
  {
    background = dual = true;
    base_costs[ RESOURCE_FOCUS ] = 0;
  }
};

struct explosive_shot_t final : public explosive_shot_base_t
{
  explosive_shot_t( hunter_t* p, util::string_view options_str ) : explosive_shot_base_t( "explosive_shot", p, p->talents.explosive_shot )
  {
    parse_options( options_str );

    if ( cleave )
      add_child( cleave );
  }

  void execute() override
  {
    explosive_shot_base_t::execute();

    if ( p()->buffs.unstable_trigger->check() )
    {
      p()->buffs.unstable_trigger->expire();
    }
    else if ( p()->talents.unstable_trigger.ok() )
    {
      p()->buffs.unstable_trigger->trigger();
    }

    if ( p()->talents.tactical_reload.ok() )
    {
      p()->buffs.lock_and_load->trigger();
    }
  }

  void queue_execute( execute_type et ) override
  {
    // Should always be foreground but just incase...
    if ( p()->buffs.unstable_trigger->check() && et == execute_type::FOREGROUND )
    {
      schedule_execute();
    }
    else
    {
      explosive_shot_base_t::queue_execute( et );
    }
  }

  bool ready() override
  {
    if ( p()->buffs.unstable_trigger->check() )
    {
      return true;
    }

    return explosive_shot_base_t::ready();
  }

  void update_ready( timespan_t cd_duration = timespan_t::min() ) override
  {
    // Recasting under Unstable Trigger does not restart the cooldown.
    if ( p()->buffs.unstable_trigger->check() )
      return;

    explosive_shot_base_t::update_ready( cd_duration );
  }

  double cost() const override
  {
    if ( p()->buffs.unstable_trigger->check() )
    {
      return 0;
    }

    return explosive_shot_base_t::cost();
  }
};

//==============================
// Survival attacks
//==============================

// Melee attack ==============================================================

struct melee_t : public auto_attack_base_t<melee_attack_t>
{
  struct wildfire_imbuement_t final : hunter_melee_attack_t
  {
    wildfire_imbuement_t( util::string_view n, hunter_t* p )
      : hunter_melee_attack_t( n, p, p->talents.wildfire_imbuement_dmg )
    {
      background = dual = true;
    }
  };

  wildfire_imbuement_t* wildfire_imbuement = nullptr;

  melee_t( util::string_view n, hunter_t* player ) 
    : auto_attack_base_t( n, player ),
      wildfire_imbuement( player->get_background_action<wildfire_imbuement_t>( "wildfire_imbuement" ) )
  {
    school             = SCHOOL_PHYSICAL;
    weapon_multiplier  = 1;
    may_glance         = true;
    may_crit           = true;

    // Dual wielders have a -19% chance to hit on melee attacks
    if ( player->dual_wield() )
      base_hit -= 0.19;
  }

  void execute() override
  {
    auto_attack_base_t::execute();

    if ( p()->buffs.wildfire_imbuement->up() )
      wildfire_imbuement->execute_on_target( target );
  }

  void impact( action_state_t* s ) override
  {
    auto_attack_base_t::impact( s );

    if ( p()->buffs.wildfire_imbuement->up() && s->result == RESULT_HIT )
      wildfire_imbuement->execute_on_target( s->target );

    if ( p()->talents.lethal_barbs.ok() && p()->rppm.lethal_barbs->trigger() )
    {
      double amount = p()->talents.lethal_barbs_energize->effectN( 1 ).base_value();

      p()->resource_gain( RESOURCE_FOCUS, amount, p()->gains.lethal_barbs, this );
      p()->trigger_aura_applied_callbacks( p()->proc_data_entries.lethal_barbs_energize, p() );
      p()->pets.main->resource_gain( RESOURCE_FOCUS, amount, p()->gains.lethal_barbs, this );
    }
  }

  double action_multiplier() const override
  {
    double am = auto_attack_base_t::action_multiplier();

    double bonus = p()->cache.mastery() * p()->mastery.spirit_bond -> effectN( 5 ).mastery_value();
    bonus *= 1 + p()->mastery.spirit_bond_buff->effectN( 1 ).percent();
      
    am *= 1 + bonus;

    return am;
  }
};

// Muzzle =============================================================

struct muzzle_t : public hunter_melee_attack_t
{
  muzzle_t( hunter_t* p, util::string_view options_str ) : hunter_melee_attack_t( "muzzle", p, p->talents.muzzle )
  {
    parse_options( options_str );

    may_miss = may_block = may_dodge = may_parry = false;
    is_interrupt = true;
  }

  void impact( action_state_t* s ) override
  {
    if( s->target->debuffs.casting->check() && p()->talents.disruptive_rounds.ok() )
      p()->resource_gain( RESOURCE_FOCUS, p()->talents.disruptive_rounds->effectN( 1 ).base_value(), p()->gains.disruptive_rounds,  this );

    hunter_melee_attack_t::impact( s );
  }

  bool target_ready( player_t* candidate_target ) override
  {
    if ( !candidate_target->debuffs.casting || !candidate_target->debuffs.casting->check() ) return false;
    return hunter_melee_attack_t::target_ready( candidate_target );
  }
};

// Harpoon ==================================================================

struct harpoon_t : public hunter_ranged_attack_t
{
  harpoon_t( hunter_t* p, util::string_view options_str ) : hunter_ranged_attack_t( "harpoon", p, p->specs.harpoon )
  {
    parse_options( options_str );

    harmful = false;
    base_teleport_distance = data().max_range();
    movement_directionality = movement_direction_type::OMNI;

    const weapon_e group = p->main_hand_weapon.group();
    if ( group != WEAPON_2H && group != WEAPON_1H && group != WEAPON_SMALL )
      background = true;
  }

  bool ready() override
  {
    // XXX: disable this for now to actually make it usable without explicit apl support for movement
    // if ( p() -> current.distance_to_move < data().min_range() )
    //  return false;

    return hunter_ranged_attack_t::ready();
  }
};

// Hatchet Toss ===============================================================================

struct hatchet_toss_t final : public hunter_ranged_attack_t
{
  hatchet_toss_t( hunter_t* p, util::string_view options_str )
    : hunter_ranged_attack_t( "hatchet_toss", p, p->specs.hatchet_toss )
  {
    parse_options( options_str );
  }
};

// Raptor Strike/Mongoose Bite ================================================================

struct melee_focus_spender_t: hunter_melee_attack_t
{
  melee_focus_spender_t( util::string_view n, hunter_t* p, const spell_data_t* s ):
    hunter_melee_attack_t( n, p, s ) {}

  void execute() override
  {
    hunter_melee_attack_t::execute();

    p()->buffs.howl_of_the_pack_leader_cooldown->extend_duration( -p()->talents.dire_summons->effectN( 4 ).time_value() );
  }

  bool ready() override
  {
    const bool has_eagle = p() -> buffs.aspect_of_the_eagle -> check();
    return ( range > 10 ? has_eagle : !has_eagle ) && hunter_melee_attack_t::ready();
  }
};

// Raptor Strike =====================================================================

// TODO move code to melee_focus_spender_t and rename it to remove unnecessary inheritance
struct raptor_strike_base_t : public melee_focus_spender_t
{
  sanctified_armaments_t* sanctified_armaments = nullptr;

  raptor_strike_base_t( util::string_view n, hunter_t* p, spell_data_ptr_t s ) : melee_focus_spender_t( n, p, s )
  {
    // BracketSim legacy (4 Oct 2026): Stinging Strike (conduit 226) - "Raptor Strike's damage is increased by X%".
    base_multiplier *= 1.0 + p->legacy_conduits.percent( 226 );
    // Audit 4 (11 Nov 2026): Wilderness Survival - "Raptor Strike deals an additional X damage" (effect 3; BfA
    // raptor_strike_base_t). Only its Wildfire Bomb cooldown half was ported.
    base_dd_adder += p->legacy_azerite.wilderness_survival.value( 3 );
    if ( p->talents.sanctified_armaments.ok() )
      sanctified_armaments = p->get_background_action<sanctified_armaments_t>( "sanctified_armaments" );
  }

  void execute() override
  {
    melee_focus_spender_t::execute();

    // Legacy Azerite: Wilderness Survival pulls in Wildfire Bomb. Battle for
    // Azeroth hung this off Mongoose Bite, which Raptor Strike replaced.
    if ( p()->legacy_azerite.wilderness_survival.ok() )
    {
      p()->cooldowns.wildfire_bomb->adjust(
          -p()->legacy_azerite.wilderness_survival.spell()->effectN( 1 ).time_value() );
    }

    // BracketSim (12 Oct 2026): only the Mongoose Fury talent (1252708) applies the buff; Raptor Strike alone does not.
    if ( p()->talents.mongoose_fury.ok() )
      p()->buffs.mongoose_fury->trigger();

    // BracketSim legacy compatibility: Flame Infusion (conduit 252). Shadowlands
    // hung this off Raptor Strike and Mongoose Bite's impact; Midnight folded
    // Mongoose Bite into Raptor Strike, which is where mongoose_fury is
    // triggered from too.
    // 12 Nov 2026 (the author "do all 7", genuine spells only): Flame Infusion is charged by Carve and Butchery, neither of
    // which Midnight Survival can learn - the Raptor Strike stand-in is gone, so it does nothing in Midnight.

    // Legacy Azerite: Primeval Intuition, also a Mongoose Bite effect in Battle
    // for Azeroth.
    p()->buffs.primeval_intuition->trigger();

    // Legacy Azerite: Blur of Talons - Agility per Raptor Strike / Mongoose Bite during Coordinated Assault, up
    // to 5 stacks. Coordinated Assault's Midnight successor is Takedown (the mapping the Shadowlands ports use).
    if ( p()->legacy_azerite.blur_of_talons.ok() && p()->buffs.takedown->check() )
      p()->buffs.blur_of_talons->trigger();

    // BracketSim legacy compatibility: Rylakstalker's Confounding Strikes.
    if ( p()->shadowlands_legacy.rylakstalkers_confounding_strikes &&
         p()->rng().roll( p()->find_spell( 336901 )->proc_chance() ) )
      p()->cooldowns.wildfire_bomb->reset( true );
  }

  void impact( action_state_t* state ) override
  {
    melee_focus_spender_t::impact( state );

    if ( sanctified_armaments )
    {
      double amount = state->result_amount * p()->talents.sanctified_armaments->effectN( 2 ).percent();
      residual_action::trigger( sanctified_armaments, state->target, amount );
    }
  }
};

struct raptor_strike_t : public raptor_strike_base_t
{
  struct swipe_t final : raptor_strike_base_t
  {
    swipe_t( hunter_t* p ) : raptor_strike_base_t( "raptor_swipe", p, p->talents.raptor_swipe_spell )
    {
      aoe = -1;
      reduced_aoe_targets = p->talents.raptor_swipe_spell->effectN( 2 ).base_value();
    }

    void execute() override
    {
      // Run before execute() as Tip is decremented in the base class
      if ( p()->talents.raptor_swipe_3.ok() && p()->buffs.tip_of_the_spear->check() )
        if ( auto pet = p()->pets.main; pet && pet->actions.strike_as_one_swipe )
          pet->actions.strike_as_one_swipe->execute_on_target( target );

      raptor_strike_base_t::execute();

      p()->buffs.raptor_swipe->expire();
    }

    void impact( action_state_t* s ) override
    {
      raptor_strike_base_t::impact( s );

      if ( p()->tier_set.mid_s3_sv_4pc.ok() && s->action->result_is_hit( s->result ) &&
           td( s->target )->dots.twilight_rot->is_ticking() )
        p()->actions.twilight_nova->execute_on_target( s->target );
    }

    double composite_da_multiplier( const action_state_t* s ) const override
    {
      double am = raptor_strike_base_t::composite_da_multiplier( s );

      if ( p()->talents.raptor_swipe_2.ok() && s->chain_target == 0 )
        am *= 1 + p()->talents.raptor_swipe_2->effectN( 2 ).percent();

      return am;
    }
  };

  struct
  {
    double chance = 0;
    swipe_t* action = nullptr;
  } swipe;

  raptor_strike_t( hunter_t* p, util::string_view options_str )
    : raptor_strike_base_t( "raptor_strike", p, p->talents.raptor_strike )
  {
    parse_options( options_str );

    if ( p->talents.raptor_swipe_spell.ok() )
    {
      swipe.action = new swipe_t( p );
      add_child( swipe.action );

      // Raptor Swipe 3 doesn't modify Raptor Swipe 1's spell data
      swipe.chance = p->talents.raptor_swipe_3.ok() 
                   ? p->talents.raptor_swipe_3->effectN( 1 ).percent()
                   : p->talents.raptor_swipe_1->effectN( 1 ).percent();
    }
  }

  void execute() override
  {
    if ( p()->buffs.raptor_swipe->up() )
    {
      swipe.action->execute();
    }
    else
    {
      raptor_strike_base_t::execute();
      
      if ( p()->rng().roll( swipe.chance ) )
        p()->buffs.raptor_swipe->trigger();
    }
  }
};

// 2026-01-23: TODO add swipe to eagle after testing

struct raptor_strike_eagle_t : public raptor_strike_base_t
{
  raptor_strike_eagle_t( hunter_t* p, util::string_view options_str )
    : raptor_strike_base_t( "raptor_strike_eagle", p, p->talents.raptor_strike_eagle )
  {
    parse_options( options_str );
  }
};

// Boomstick ===========================================================================
struct boomstick_t : public hunter_spell_t
{
  struct boomstick_tick_t : public hunter_ranged_attack_t
  {
    boomstick_tick_t( util::string_view n, hunter_t* p ) 
      : hunter_ranged_attack_t( n, p, p->talents.boomstick->effectN( 1 ).trigger() )
    {
      aoe                         = -1;
      background                  = true;
      may_crit                    = true;
      radius                      = data().max_range();
      reduced_aoe_targets         = p->talents.boomstick->effectN( 2 ).base_value();
      decrements_tip_of_the_spear = false;
    }
    
    double composite_da_multiplier( const action_state_t* s ) const override
    {
      double dm = hunter_ranged_attack_t::composite_da_multiplier( s );

      if ( p()->buffs.tip_of_the_spear_boomstick->up() )
        dm *= 1 + p()->talents.tip_of_the_spear_boomstick_buff->effectN( 1 ).percent();

      double shellshock_bonus = p()->talents.shellshock->effectN( 1 ).percent();
      if ( s->n_targets > 1 )
      {
        shellshock_bonus = 
          std::max( 0.0, shellshock_bonus - s->n_targets * p()->talents.shellshock->effectN( 2 ).percent() );
      }
      dm *= 1 + shellshock_bonus;

      dm *= 1 + ( p()->buffs.hogstrider->check() * p()->talents.hogstrider_buff->effectN( 2 ).percent() );

      return dm;
    }
  };

  boomstick_tick_t* boomstick_tick = nullptr;

  boomstick_t( hunter_t* p, util::string_view options_str ) 
    : hunter_spell_t( "boomstick", p, p->talents.boomstick ),
      boomstick_tick( p->get_background_action<boomstick_tick_t>( "boomstick_damage" ) )
  {
    parse_options( options_str );

    channeled                   = true;
    tick_zero                   = true;
    decrements_tip_of_the_spear = false;

    add_child( boomstick_tick );
  }

  void execute() override
  {
    if ( p()->buffs.tip_of_the_spear->up() )
    {
      p()->buffs.tip_of_the_spear->decrement();
      p()->buffs.tip_of_the_spear_boomstick->trigger();

      p()->buffs.stargazer->trigger();

      p()->trigger_eagles_mark( target, true );

      if ( p()->cooldowns.strike_as_one->up() )
      {
        if ( auto pet = p()->pets.main; pet && pet->actions.strike_as_one )
        {
          pet->actions.strike_as_one->execute_on_target( target );
          p()->cooldowns.strike_as_one->start();
        }
      }
    }

    if ( p()->talents.grenade_juggler.ok() )
      p()->buffs.grenade_juggler->trigger();
    
    hunter_spell_t::execute();

    if ( p()->tier_set.mid_s3_sv_2pc.ok() )
      p()->actions.twilight_rot->execute_on_target( target );
  }

  void tick( dot_t* dot ) override
  {
    hunter_spell_t::tick( dot );

    boomstick_tick->execute_on_target( dot->target );

    if ( p()->tier_set.mid_s2_sv_4pc.ok() && p()->buffs.mongoose_fury->check() )
      p()->buffs.mongoose_fury->extend_async_duration( p()->tier_set.mid_s2_sv_4pc->effectN( 1 ).time_value() );

    if ( p()->talents.mongoose_rounds.ok() )
      p()->buffs.mongoose_fury->trigger( as<int>( p()->talents.mongoose_rounds->effectN( 1 ).base_value() ) );

    if ( p()->talents.wildfire_shells.ok() )
      p()->cooldowns.wildfire_bomb->adjust( -p()->talents.wildfire_shells->effectN( 1 ).time_value() );
  }

  void last_tick( dot_t* dot ) override
  {
    hunter_spell_t::last_tick( dot );

    p()->buffs.tip_of_the_spear_boomstick->expire();

    p()->buffs.hogstrider->expire();
  }
};

// Takedown =================================================================

struct takedown_t : public hunter_spell_t
{
  struct damage_t final : hunter_melee_attack_t
  {
    damage_t( util::string_view n, hunter_t* p ) : hunter_melee_attack_t( n, p, p->talents.takedown_dmg )
    {
      background = true;
    }
  };

  damage_t* damage = nullptr;

  takedown_t( hunter_t* p, util::string_view options_str ) : hunter_spell_t( "takedown", p, p->talents.takedown )
  {
    parse_options( options_str );

    base_teleport_distance  = data().max_range();
    movement_directionality = movement_direction_type::OMNI;

    energize_type     = action_energize::ON_CAST;
    energize_resource = RESOURCE_FOCUS;
    energize_amount   = p->talents.takedown_energize->effectN( 1 ).base_value();

    // Only the background damage action consumes a Tip stack.
    decrements_tip_of_the_spear = false;

    damage = p->get_background_action<damage_t>( "takedown_damage" );
    add_child( damage );
  }

  void execute() override
  {
    // With Twin Fangs, Takedown applies 3 Tip stacks and then consumes one for its damage
    if ( p()->talents.twin_fangs.ok() )
      p()->buffs.tip_of_the_spear->trigger( as<int>( p()->talents.twin_fangs->effectN( 1 ).base_value() ) );

    hunter_spell_t::execute();

    if ( p()->tier_set.mid_s3_sv_2pc.ok() )
      p()->actions.twilight_rot->execute_on_target( target );

    // Takedown's Buff is applied before the damage event
    // BracketSim legacy compatibility: Deadly Tandem (conduit 251) lengthened Coordinated Assault, whose successor
    // Takedown is; the conduit's value is in milliseconds.
    if ( p()->legacy_conduits.has( 251 ) )
      p()->buffs.takedown->trigger( p()->buffs.takedown->buff_duration() + timespan_t::from_millis( p()->legacy_conduits.value( 251 ) ) );
    else
      p()->buffs.takedown->trigger();

    if ( p()->talents.lunar_calling.ok() )
      p()->trigger_eagles_mark( target, true, true );

    damage->execute_on_target( target );
    if ( auto pet = p()->pets.main; pet && pet->actions.takedown )
      pet->actions.takedown->execute_on_target( target );

    if ( p()->talents.stampede.ok() )
    {
      p()->buffs.stampede_incoming->trigger();
      p()->trigger_howl_of_the_pack_leader();
    }

    if ( p()->talents.moonlight_chakram.ok() )
      p()->buffs.moonlight_chakram->trigger();
  }
};

} // end namespace attacks

// ==========================================================================
// Hunter Spells
// ==========================================================================

namespace spells
{

// Summon Pet ===============================================================

struct summon_pet_t: public hunter_spell_t
{
  bool opt_disabled;
  pet_t* pet;

  summon_pet_t( hunter_t* p, util::string_view options_str ):
    hunter_spell_t( "summon_pet", p, p->specs.call_pet ),
    opt_disabled( false ), pet( nullptr )
  {
    parse_options( options_str );

    harmful = false;
    callbacks = false;
    ignore_false_positive = true;

    opt_disabled = util::str_compare_ci( p -> options.summon_pet_str, "disabled" );

    target = player;
  }

  void init_finished() override
  {
    if ( !pet && !opt_disabled )
      pet = player -> find_pet( p() -> options.summon_pet_str );

    if ( !pet && ( p() -> specialization() != HUNTER_MARKSMANSHIP || p()->talents.unbreakable_bond.ok() ) )
    {
      throw sc_invalid_apl_argument(
        fmt::format( "Unable to find pet '{}' for summons.", p()->options.summon_pet_str ) );
    }

    hunter_spell_t::init_finished();
  }

  void execute() override
  {
    hunter_spell_t::execute();

    pet -> type = PLAYER_PET;
    pet -> summon();

    if ( p() -> main_hand_attack ) p() -> main_hand_attack -> cancel();
  }

  bool ready() override
  {
    if ( opt_disabled || p() -> pets.main == pet || ( p()->specialization() == HUNTER_MARKSMANSHIP && !p()->talents.unbreakable_bond.ok() ) )
      return false;

    return hunter_spell_t::ready();
  }
};

// Base Trap =========================================================================

struct trap_base_t : hunter_spell_t
{
  timespan_t precast_time;

  trap_base_t( util::string_view n, hunter_t* p, spell_data_ptr_t s ) :
    hunter_spell_t( n, p, s )
  {
    add_option( opt_timespan( "precast_time", precast_time ) );

    harmful = may_miss = false;
  }

  void init() override
  {
    hunter_spell_t::init();

    precast_time = clamp( precast_time, 0_ms, cooldown -> duration );
  }

  void execute() override
  {
    hunter_spell_t::execute();

    adjust_precast_cooldown( precast_time );
  }

  // BracketSim legacy compatibility: Nesingwary's Trapping Apparatus (7004).
  // The buff existed and its chance was gated on the flag, but nothing in the
  // engine ever triggered it. Every trap that lands pays 45 focus at once -
  // effect 1 of spell 336744 - and arms the generation buff for five seconds.
  void impact( action_state_t* s ) override
  {
    hunter_spell_t::impact( s );

    if ( !p()->shadowlands_legacy.nesingwarys_apparatus )
      return;

    const double amount =
        p()->buffs.legacy_nesingwarys_apparatus->data().effectN( 1 ).resource( RESOURCE_FOCUS );
    p()->resource_gain( RESOURCE_FOCUS, amount, p()->gains.legacy_nesingwarys_apparatus, this );
    p()->buffs.legacy_nesingwarys_apparatus->trigger();
  }

  timespan_t travel_time() const override
  {
    timespan_t time_to_travel = hunter_spell_t::travel_time();
    if ( is_precombat )
      return std::max( 0_ms, time_to_travel - precast_time );
    return time_to_travel;
  }
};

// Freezing Trap ============================================================================

struct freezing_trap_t : public trap_base_t
{
  freezing_trap_t( hunter_t* p, util::string_view options_str )
    : trap_base_t( "freezing_trap", p, p->specs.freezing_trap )
  {
    parse_options( options_str );
  }
};

// Tar Trap (Hunter Talent) ==============================================================

struct tar_trap_t : public trap_base_t
{
  timespan_t debuff_duration;

  // BracketSim legacy compatibility: Tar Trap was baseline in Shadowlands; Soulforge Embers and Nesingwary's Trapping
  // Apparatus bring the button back (187698) for a character without the Midnight talent.
  static spell_data_ptr_t tar_trap_spell( hunter_t* p )
  {
    if ( !p->talents.tar_trap.ok() &&
         ( p->shadowlands_legacy.soulforge_embers || p->shadowlands_legacy.nesingwarys_apparatus ) )
      return p->find_spell( 187698 );
    return p->talents.tar_trap;
  }

  tar_trap_t( hunter_t* p, util::string_view options_str ) :
    trap_base_t( "tar_trap", p, tar_trap_spell( p ) )
  {
    parse_options( options_str );

    debuff_duration = p -> find_spell( 13810 ) -> duration();
  }

  void impact( action_state_t* s ) override
  {
    trap_base_t::impact( s );

    p() -> state.tar_trap_aoe = make_event<events::tar_trap_aoe_t>( *p() -> sim, p(), s -> target, debuff_duration );
  }
};

// Flare + Soulforge Embers (BracketSim legacy compatibility) =================================================
// Soulforge Embers (bonus 7005): "Launching a Flare into your Tar Trap causes up to 5 enemies inside of the Tar Trap
// to burn for (240% of Attack Power) Fire damage over 12 sec" - the burn is 336746 (Fire every 2 sec for 12 sec, 0.4 AP a
// tick = the tooltip's 240%), as Shadowlands used (9.2.7 sc_hunter.cpp:4859); 25 Nov 2026 audit #32: it was 331269
// (0.35 AP, 210%) on a wrong note that 336746 had no damage here. Beyond 5 targets reduced by sqrt(5/n), as
// Shadowlands SimulationCraft did. Midnight has no Flare action, so it is added here.
struct legacy_flare_t : hunter_spell_t
{
  struct soulforge_embers_t final : hunter_spell_t
  {
    soulforge_embers_t( util::string_view n, hunter_t* p ) : hunter_spell_t( n, p, p->find_spell( 336746 ) )
    {
      background = true;
      aoe = -1;
      reduced_aoe_targets = p->find_spell( 336745 )->effectN( 1 ).base_value();
    }

    double calculate_tick_amount( action_state_t* state, double mult ) const override
    {
      if ( reduced_aoe_targets > 0 && as<double>( state->n_targets ) > reduced_aoe_targets )
        mult *= std::sqrt( reduced_aoe_targets / state->n_targets );
      return hunter_spell_t::calculate_tick_amount( state, mult );
    }
  };

  soulforge_embers_t* soulforge_embers = nullptr;

  legacy_flare_t( hunter_t* p, util::string_view options_str ) : hunter_spell_t( "flare", p, p->find_spell( 1543 ) )
  {
    parse_options( options_str );
    harmful = false;

    if ( p->shadowlands_legacy.soulforge_embers )
    {
      soulforge_embers = p->get_background_action<soulforge_embers_t>( "soulforge_embers" );
      add_child( soulforge_embers );
    }
  }

  void execute() override
  {
    hunter_spell_t::execute();

    if ( soulforge_embers && p()->state.tar_trap_aoe )
      soulforge_embers->execute_on_target( target );
  }
};

// Kill Command (Beast Mastery/Survival Talent) =============================================================

struct kill_command_t: public hunter_spell_t
{
  struct {
    double chance = 0; 
  } deathblow;

  struct
  {
    timespan_t extension = 0_s;
    timespan_t cap = 0_s;
  } fury_of_the_wyvern;

  // Legacy Azerite: Dire Consequences - "and has a chance to summon a Dire Beast"
  // (Battle for Azeroth: 1 RPPM, attack-speed scaled, x0.65 for Beast Mastery).
  real_ppm_t* legacy_dire_consequences = nullptr;

  kill_command_t( hunter_t* p, util::string_view options_str, const spell_data_t* s ) : hunter_spell_t( "kill_command", p, s )
  {
    parse_options( options_str );

    if ( p->legacy_azerite.dire_consequences.ok() )
    {
      legacy_dire_consequences = p->get_rppm( "dire_consequences", 1.0, 1.0, RPPM_AUTO_ATTACK_SPEED );
      if ( p->specialization() == HUNTER_BEAST_MASTERY )
        legacy_dire_consequences->set_modifier( 0.65 );
    }

    if ( p->specialization() == HUNTER_BEAST_MASTERY )
    {
      if ( p->talents.soul_drinker.ok() )
        deathblow.chance = p->talents.soul_drinker->effectN( 1 ).percent();
      
      if ( p->talents.fury_of_the_wyvern.ok() )
      {
        fury_of_the_wyvern.extension = p->talents.fury_of_the_wyvern->effectN( 2 ).time_value();
        fury_of_the_wyvern.cap = timespan_t::from_seconds( p->talents.fury_of_the_wyvern->effectN( 4 ).base_value() );
      }
    }
  }

  // BracketSim legacy (11 Nov 2026): Flamewaker's Cobra Sting - "Cobra Shot has a 25% chance to make your next Kill
  // Command consume no Focus" (336826 effect 1, -100% cost). The buff was triggered but never made anything free.
  double cost() const override
  {
    double c = hunter_spell_t::cost();
    if ( p()->buffs.legacy_flamewakers_cobra_sting->check() )
      c *= 1.0 + p()->buffs.legacy_flamewakers_cobra_sting->data().effectN( 1 ).percent();
    return c;
  }

  void execute() override
  {
    hunter_spell_t::execute();

    p()->buffs.legacy_flamewakers_cobra_sting->decrement();

    if ( legacy_dire_consequences && legacy_dire_consequences->trigger() )
      p()->pets.dire_beast.spawn( pets::dire_beast_duration( p(), p()->talents.dire_beast_summon->duration() ).first );

    for ( auto pet : pets::active<pets::hunter_main_pet_base_t>( p()->pets.main, p()->pets.animal_companion, p()->pets.natures_ally_pet.active_pet() ) )
      pet -> actions.kill_command -> execute_on_target( target );

    if ( p()->talents.wildspeaker.ok() )
    {
      for ( auto pet : p()->active_pets )
      {
        pets::dire_critter_t* dire_critter = dynamic_cast<pets::dire_critter_t*>( pet );
        if ( dire_critter )
          dire_critter->actions.kill_command->execute_on_target( target );
      }
    }

    if ( p()->talents.pact_of_the_hollow.ok() )
      for ( auto pet : p()->pets.dark_hound.active_pets() )
        pet->actions.shadow_thrash->execute();

    p()->consume_howl_of_the_pack_leader( target );

    int tip_stacks = 1;
    tip_stacks += as<int>( p()->talents.primal_surge->effectN( 1 ).base_value() );
    p()->buffs.tip_of_the_spear->trigger( tip_stacks );

    if ( p()->talents.dire_command && p()->accumulated_rng.dire_command->trigger() )
    {
      p()->spawn_dire_beast( p()->talents.dire_beast_summon->duration() );
      p()->procs.dire_command->occur();
    }

    // BracketSim legacy compatibility: Dire Command, runeforge 7007, spell
    // 336819. "Kill Command has a 30% chance to also summon a Dire Beast to
    // attack your target for 8 sec."
    //
    // DETECTED BUT NEVER READ. The flag was set from the bonus id and nothing
    // anywhere asked for it, so the legendary equipped, showed its tooltip, and
    // did nothing - the same shape as Rylakstalker's Piercing Fangs above.
    //
    // A SEPARATE ROLL from the modern talent of the same name, deliberately.
    // The talent uses accumulated_rng (a smoothed distribution that remembers
    // its own misses); the legendary is a flat 30% in its own spell data, and
    // in game the two were different sources that both got to fire. Folding
    // the legendary's chance into the talent's accumulator would silently make
    // a hunter WITH the talent gain less from the legendary than one without,
    // which is the wrong shape as well as the wrong number.
    //
    // `procs.dire_command` is only created when the talent is taken, so it is
    // not counted here - it would be a null dereference for a hunter wearing
    // the legendary without the talent, which is most of them at these
    // brackets.
    if ( p()->shadowlands_legacy.dire_command &&
         p()->rng().roll( p()->find_spell( 336819 )->effectN( 1 ).percent() ) )
    {
      p()->spawn_dire_beast( p()->talents.dire_beast_summon->duration() );
    }

    if ( p()->talents.soul_drinker.ok() )
    {
      if ( rng().roll( deathblow.chance ) )
        p()->trigger_deathblow();
    }

    p()->cooldowns.wildfire_bomb->adjust( -p()->talents.wildfire_infusion->effectN( 1 ).time_value() );

    p()->buffs.howl_of_the_pack_leader_cooldown->extend_duration( -p()->talents.dire_summons->effectN( p()->specialization() == HUNTER_BEAST_MASTERY ? 1 : 2 ).time_value() );
    
    if ( p()->buffs.wyverns_cry->check() && p()->state.fury_of_the_wyvern_extension < fury_of_the_wyvern.cap )
    {
      p()->buffs.wyverns_cry->extend_duration( fury_of_the_wyvern.extension );
      p()->state.fury_of_the_wyvern_extension += fury_of_the_wyvern.extension;
      p()->state.fury_of_the_wyvern_extendable = p()->state.fury_of_the_wyvern_extension < fury_of_the_wyvern.cap;
    }

    p()->buffs.natures_ally_3->expire();
  }

  double cost_pct_multiplier() const override
  {
    double multiplier = hunter_spell_t::cost_pct_multiplier();

    if ( p()->specialization() == HUNTER_BEAST_MASTERY && p()->tier_set.mid_s3_bm_4pc.ok() &&
         p()->buffs.void_claws->up() )
      multiplier *= 1 + p()->tier_set.mid_s3_bm_void_claws->effectN( 3 ).percent();

    return multiplier;
  }

  double recharge_rate_multiplier( const cooldown_t& cd ) const override
  {
    double multiplier = hunter_spell_t::recharge_rate_multiplier( cd );

    if ( p()->specialization() == HUNTER_BEAST_MASTERY && p()->tier_set.mid_s3_bm_4pc.ok() &&
         p()->buffs.void_claws->up() )
      multiplier *= 1 + p()->tier_set.mid_s3_bm_void_claws->effectN( 2 ).percent();

    return multiplier;
  }

  bool target_ready( player_t* candidate_target ) override
  {
    if ( p()->pets.main &&
         p()->pets.main->hunter_main_pet_base_t::actions.kill_command->target_ready( candidate_target ) )
      return hunter_spell_t::target_ready( candidate_target );

    return false;
  }

  bool ready() override
  {
    if ( p()->pets.main &&
         p()->pets.main->hunter_main_pet_base_t::actions.kill_command->ready() ) // Range check from the pet.
    {
        return hunter_spell_t::ready();
    }

    return false;
  }

  std::unique_ptr<expr_t> create_expression(util::string_view expression_str) override
  {
    if ( expression_str == "damage" )
    {
      auto pet = p()->find_pet( p()->options.summon_pet_str );
      if ( pet )
      {
        auto kc = pet->find_action( "kill_command" );
        if ( kc )
          return std::make_unique<pet_amount_expr_t>( expression_str, *this, *kc );
      }
    }

    return hunter_spell_t::create_expression( expression_str );
  }
};

//==============================
// Beast Mastery spells
//==============================

// Bestial Wrath ============================================================

struct bestial_wrath_t: public hunter_ranged_attack_t
{
  timespan_t precast_time = 0_ms;

  bestial_wrath_t( hunter_t* p, util::string_view options_str ) : hunter_ranged_attack_t( "bestial_wrath", p, p -> talents.bestial_wrath )
  {
    add_option( opt_timespan( "precast_time", precast_time ) );
    parse_options( options_str );

    precast_time = clamp( precast_time, 0_ms, data().duration() );
  }

  bool usable_precombat() const override
  {
    return true;
  }

  void execute() override
  {
    hunter_ranged_attack_t::execute();

    trigger_buff( p() -> buffs.bestial_wrath, precast_time );

    // Legacy Azerite: Haze of Rage.
    trigger_buff( p()->buffs.haze_of_rage, precast_time );

    if ( p()->talents.natures_ally_1.ok() )
      p()->pets.natures_ally_pet.spawn( p()->talents.natures_ally_1_summon->duration() );

    if ( p()->tier_set.mid_s1_bm_4pc->ok() ) 
      p()->spawn_dire_beast( p()->tier_set.mid_s1_bm_4pc->effectN( 1 ).time_value() );

    for ( auto pet : pets::active<pets::hunter_main_pet_base_t>( p()->pets.main, p()->pets.animal_companion ) )
    {
      // Assume the pet is out of range / not engaged when precasting.
      if ( !is_precombat )
        pet->actions.bestial_wrath->execute_on_target( target );

      // 2026-09-07: Despite the buff being applied first in game, the damage does not benefit from it for the main pet and AC...
      //             for simplicity of modelling, just trigger the buff straight afterwards.
      trigger_buff( pet->buffs.bestial_wrath, precast_time );
    }

    // 2026-07-11: Apex pets have funky delays on Bestial Wrath's buff trigger and damage event
    //             Using timings based on log data
    if ( auto pet = p()->pets.natures_ally_pet.active_pet() )
    {
      make_event( sim, 450_ms, [ this, pet ]() { trigger_buff( pet->buffs.bestial_wrath, precast_time ); } );
      
      if ( !is_precombat )
        make_event( sim, 1.5_s, [ this, pet ]() { pet->actions.bestial_wrath->execute_on_target( target ); } );
    }

    if ( p()->talents.wildspeaker.ok() )
    {
      for ( auto pet : p()->active_pets )
      {
        pets::dire_critter_t* dire_critter = dynamic_cast<pets::dire_critter_t*>( pet );
        if ( dire_critter )
          dire_critter->buffs.bestial_wrath->trigger();
      }
    }

    adjust_precast_cooldown( precast_time );

    if ( p()->talents.scent_of_blood.ok() )
      p()->cooldowns.barbed_shot->reset( true, as<int>( p()->talents.scent_of_blood->effectN( 1 ).base_value() ) );

    if ( p()->talents.bloody_frenzy.ok() )
      p()->buffs.bloody_frenzy->trigger();

    if ( p()->talents.bloodshed.ok() )
    {
      for ( auto pet : pets::active<pets::hunter_main_pet_base_t>( p()->pets.main, p()->pets.animal_companion, p()->pets.natures_ally_pet.active_pet() ) )
        pet->actions.bloodshed->execute_on_target( target );
    }

    if ( p()->talents.thundering_hooves.ok() )
    {
      // 01/02/2026 - The pet summoned by Nature's Ally does not benefit from Thundering Hooves 
      if( !p()->bugs )
        for ( auto pet : pets::active<pets::stable_pet_t>( p()->pets.main, p()->pets.animal_companion, p()->pets.natures_ally_pet.active_pet() ) )
          pet->actions.thundering_hooves->execute_on_target( target );
      else
        for ( auto pet : pets::active<pets::stable_pet_t>( p()->pets.main, p()->pets.animal_companion ) )
          pet->actions.thundering_hooves->execute_on_target( target );
    }

    if ( p()->talents.withering_fire.ok() )
    {
      p()->buffs.withering_fire->trigger();
      p()->trigger_deathblow( true );
    }
    
    if ( p()->talents.wailing_dead.ok() )
    {
      bool force_hound = true;
      p()->spawn_dire_beast( p()->talents.corpsecaller_hound_summon->duration(), force_hound );
      p()->buffs.wailing_arrow->trigger();
    }
      

    if ( p()->talents.stampede.ok() )
    {
      p()->buffs.stampede_incoming->trigger();
      p()->trigger_howl_of_the_pack_leader();
    }
  }

  bool ready() override
  {
    if ( !p() -> pets.main )
      return false;

    return hunter_ranged_attack_t::ready();
  }
};

// Wild Thrash =============================================================

struct wild_thrash_t : public hunter_spell_t
{
  wild_thrash_t( hunter_t* p, util::string_view options_str ) : hunter_spell_t( "wild_thrash", p, p->talents.wild_thrash_player )
  {
    parse_options( options_str );
  }

  void execute() override
  {
    hunter_spell_t::execute();

    for ( auto pet : pets::active<pets::hunter_main_pet_base_t>( p()->pets.main, p()->pets.animal_companion, p()->pets.natures_ally_pet.active_pet() ) )
      pet->actions.wild_thrash->execute();

    if ( p()->talents.beast_cleave->ok() )
    {
      p()->buffs.beast_cleave->trigger();

      for ( auto pet : pets::active<pets::hunter_pet_t>( p()->pets.main, p()->pets.animal_companion, p()->pets.natures_ally_pet.active_pet() ) )
        pet->buffs.beast_cleave->trigger();
    }
  }

  bool target_ready( player_t* candidate_target ) override
  {
    if ( p()->pets.main &&
         p()->pets.main->hunter_main_pet_base_t::actions.wild_thrash->target_ready( candidate_target ) )
      return hunter_spell_t::target_ready( candidate_target );

    return false;
  }

  bool ready() override
  {
    if ( p()->pets.main &&
         p()->pets.main->hunter_main_pet_base_t::actions.wild_thrash->ready() )  // Range check from the pet.
    {
      return hunter_spell_t::ready();
    }

    return false;
  }
};

//==============================
// Marksmanship spells
//==============================

// Harrier's Cry ===========================================================

struct harriers_cry_t: public hunter_spell_t
{
  harriers_cry_t( hunter_t* p, util::string_view options_str ) : hunter_spell_t( "harriers_cry", p, p->find_spell( 466904 ) )
  {
    parse_options( options_str );

    harmful = false;
    track_cd_waste = false;
  }

  void execute() override
  {
    hunter_spell_t::execute();

    // use indices since it's possible to spawn new actors when bloodlust is triggered
    for ( size_t i = 0; i < sim->player_non_sleeping_list.size(); i++ )
    {
      auto* p = sim->player_non_sleeping_list[ i ];
      if ( p->is_pet() || p->buffs.exhaustion->check() )
        continue;

      p->buffs.bloodlust->trigger();
      p->buffs.exhaustion->trigger();
    }
  }

  bool ready() override
  {
    if ( !sim->overrides.bloodlust )
      return false;

    return hunter_spell_t::ready();
  }
};

// Trueshot =================================================================

// BracketSim legacy compatibility: Shadowlands covenant abilities ==========
// Damage, cooldown and cost all come from the covenant spells themselves.

struct legacy_resonating_arrow_t : public hunter_spell_t
{
  legacy_resonating_arrow_t( hunter_t* p, util::string_view options_str )
    : hunter_spell_t( "resonating_arrow", p, p->legacy_covenant.resonating_arrow )
  {
    parse_options( options_str );
    aoe = -1;
    may_miss = false;
  }

  void execute() override
  {
    hunter_spell_t::execute();
    // BracketSim legacy compatibility: the soulbind traits that ride this
    // covenant ability. The shared player_t layer owns them because they are
    // identical on every class bar a duration that tracks whatever ability
    // they ride; only the host and its cooldown are class knowledge.
    player->legacy_soulbinds.covenant_ability_cast( player, legacy_soulbind::COVENANT_KYRIAN,
                                            cooldown );
    // BracketSim legacy (27 Sep 2026): the old port cast 308491 and nothing else - Kyrian hunters never got
    // the +30% crit (60 Survival/BM Kyrian: 5.5 casts, 0%).
    p()->buffs.legacy_resonating_arrow->trigger();

    // BracketSim legacy compatibility: Pact of the Soulstalkers.
    p()->buffs.legacy_pact_of_the_soulstalkers->trigger();
  }
};

struct legacy_flayed_shot_t : public hunter_ranged_attack_t
{
  legacy_flayed_shot_t( hunter_t* p, util::string_view options_str )
    : hunter_ranged_attack_t( "flayed_shot", p, p->legacy_covenant.flayed_shot )
  {
    parse_options( options_str );
  }

  void tick( dot_t* d ) override
  {
    hunter_ranged_attack_t::tick( d );

    // Every tick can hand out Flayer's Mark, which resets Kill Shot. The buff
    // carries its own chance, so no number is invented here.
    if ( p()->buffs.legacy_flayers_mark->trigger() )
    {
      p()->cooldowns.kill_shot->reset( true );

      // BracketSim legacy compatibility: Empowered Release (conduit 139).
      if ( p()->legacy_conduits.has( 139 ) )
        p()->buffs.legacy_empowered_release->trigger();
    }
  }

  void execute() override
  {
    hunter_ranged_attack_t::execute();

    // BracketSim legacy compatibility: the soulbind traits that ride this
    // covenant ability. The shared player_t layer owns them because they are
    // identical on every class bar a duration that tracks whatever ability
    // they ride; only the host and its cooldown are class knowledge.
    player->legacy_soulbinds.covenant_ability_cast( player, legacy_soulbind::COVENANT_VENTHYR,
                                            cooldown );
  }
};

struct legacy_death_chakram_t : public hunter_ranged_attack_t
{
  // BracketSim legacy (27 Sep 2026), from upstream's shadowlands branch: on ONE target the chakram hits once, then
  // 325037 hits it 6 more times (850 ms, then every 630 ms), each x1.15 the last; every hit gives 3 Focus (325028
  // effect 4) and refreshes the debuff (+10% damage taken from the hunter, pet and guardians). The old port hit once:
  // 60 Survival/BM Necrolord 0.05-0.07% of damage.
  struct st_hit_t final : public hunter_ranged_attack_t
  {
    int hit_number = 0;
    st_hit_t( util::string_view n, hunter_t* p ) : hunter_ranged_attack_t( n, p, p->find_spell( 325037 ) )
    {
      background = dual = true;
      chain_multiplier = p->legacy_covenant.death_chakram->effectN( 1 ).chain_multiplier();
      energize_type = action_energize::PER_HIT;
      energize_resource = RESOURCE_FOCUS;
      energize_amount = p->legacy_covenant.death_chakram->effectN( 4 ).base_value();
      // BracketSim legacy (4 Oct 2026): Necrotic Barrage (conduit 143) - "+2 Focus and X% more damage".
      if ( p->legacy_conduits.has( 143 ) )
      {
        energize_amount += 2;
        base_multiplier *= 1.0 + p->legacy_conduits.percent( 143 );
      }
    }
    double action_multiplier() const override
    {
      return hunter_ranged_attack_t::action_multiplier() * std::pow( chain_multiplier, hit_number );
    }
    void impact( action_state_t* st ) override
    {
      hunter_ranged_attack_t::impact( st );
      td( st->target )->debuffs.legacy_death_chakram->trigger();
    }
  };
  st_hit_t* st_hit = nullptr;
  action_t* munitions;

  legacy_death_chakram_t( hunter_t* p, util::string_view options_str )
    : hunter_ranged_attack_t( "death_chakram", p, p->legacy_covenant.death_chakram ),
      munitions( nullptr )
  {
    parse_options( options_str );

    // The spell's effect 1 is a server-side script, so SimulationCraft builds no
    // damage from it on its own; the attack power coefficient, chain count and
    // chain multiplier are all still in that effect, so they are read off it.
    attack_power_mod.direct = data().effectN( 1 ).ap_coeff();
    aoe                     = data().effectN( 1 ).chain_target();
    chain_multiplier        = data().effectN( 1 ).chain_multiplier();
    school                  = data().get_school_type();
    energize_type           = action_energize::PER_HIT;
    energize_resource       = RESOURCE_FOCUS;
    energize_amount         = data().effectN( 4 ).base_value();
    // 25 Nov 2026 audit #33: Necrotic Barrage sits on the shared base of the throw and its follow-ups (9.2.7
    // sc_hunter.cpp:2934-2946), so the first throw gets it too.
    if ( p->legacy_conduits.has( 143 ) )
    {
      energize_amount += 2;
      base_multiplier *= 1.0 + p->legacy_conduits.percent( 143 );
    }

    st_hit = p->get_background_action<st_hit_t>( "death_chakram_st" );
    add_child( st_hit );

    // BracketSim legacy compatibility: Bag of Munitions.
    if ( p->shadowlands_legacy.bag_of_munitions )
    {
      munitions = p->get_background_action<attacks::explosive_shot_background_t>( "explosive_shot_munitions" );
      add_child( munitions );
    }
  }

  void impact( action_state_t* s ) override
  {
    hunter_ranged_attack_t::impact( s );

    td( s->target )->debuffs.legacy_death_chakram->trigger();

    // One target: 6 more hits of 325037 (upstream single_target_event_t).
    if ( s->n_targets == 1 && st_hit )
    {
      const int max_hits = as<int>( data().effectN( 1 ).chain_target() );
      player_t* t = s->target;
      for ( int n = 1; n < max_hits; n++ )
      {
        make_event( *sim, 850_ms + 630_ms * ( n - 1 ), [ this, t, n ]() {
          if ( t->is_sleeping() )
            return;
          st_hit->hit_number = n;
          st_hit->execute_on_target( t );
        } );
      }
    }

    // Effect 1 of the runeforge is how many of the chakram's targets get an
    // Explosive Shot.
    if ( munitions &&
         s->chain_target < p()->find_spell( 356264 )->effectN( 1 ).base_value() )
      munitions->execute_on_target( s->target );
  }

  void execute() override
  {
    hunter_ranged_attack_t::execute();

    // BracketSim legacy compatibility: the soulbind traits that ride this
    // covenant ability. The shared player_t layer owns them because they are
    // identical on every class bar a duration that tracks whatever ability
    // they ride; only the host and its cooldown are class knowledge.
    player->legacy_soulbinds.covenant_ability_cast( player, legacy_soulbind::COVENANT_NECROLORD,
                                            cooldown );
  }
};

struct legacy_wild_spirits_t : public hunter_spell_t
{
  // BracketSim legacy (27 Sep 2026), ported from upstream's shadowlands branch. The cast (328231) only
  // triggers missiles, so the old port dealt NOTHING (60 Survival/BM/MM: 3 casts, 0 damage). 328837 is the
  // area aura: its effect 3 is the 25% AP initial hit, and for 15 s every damaging ability of the hunter or
  // pet procs 328757 (38.5% AP). Wild Mark (328275) adds 5% damage taken from the hunter, pet and guardians.
  struct damage_t final : hunter_spell_t
  {
    damage_t( util::string_view n, hunter_t* p ) : hunter_spell_t( n, p, p->find_spell( 328837 ) )
    {
      // BracketSim legacy (4 Oct 2026): Spirit Attunement (conduit 140) - X% more Wild Spirits damage.
      base_multiplier *= 1.0 + p->legacy_conduits.percent( 140 );
      dual = true;
      background = true;
      aoe = -1;
      legacy_triggers_wild_spirits = false;
    }

    void execute() override
    {
      hunter_spell_t::execute();
      p()->buffs.legacy_wild_spirits->trigger();
    }
  };

  struct proc_t final : hunter_spell_t
  {
    proc_t( util::string_view n, hunter_t* p ) : hunter_spell_t( n, p, p->find_spell( 328757 ) )
    {
      background = true;
      proc = true;
      callbacks = false;
      legacy_triggers_wild_spirits = false;
      base_multiplier *= 1.0 + p->legacy_conduits.percent( 140 );  // Spirit Attunement (conduit 140)
      // Upstream: 2020-12-07 hotfix, +25% for Marksmanship, not in the spell data.
      if ( p->specialization() == HUNTER_MARKSMANSHIP )
        base_multiplier *= 1.25;
    }
  };

  legacy_wild_spirits_t( hunter_t* p, util::string_view options_str )
    : hunter_spell_t( "wild_spirits", p, p->legacy_covenant.wild_spirits )
  {
    parse_options( options_str );
    may_miss = false;
    legacy_triggers_wild_spirits = false;

    impact_action = p->get_background_action<damage_t>( "wild_spirits_damage" );
    impact_action->stats = stats;
    stats->action_list.push_back( impact_action );

    p->actions.legacy_wild_spirits_proc = p->get_background_action<proc_t>( "wild_spirits_proc" );
    add_child( p->actions.legacy_wild_spirits_proc );
  }

  void execute() override
  {
    hunter_spell_t::execute();
    // BracketSim legacy compatibility: the soulbind traits that ride this
    // covenant ability. The shared player_t layer owns them because they are
    // identical on every class bar a duration that tracks whatever ability
    // they ride; only the host and its cooldown are class knowledge.
    player->legacy_soulbinds.covenant_ability_cast( player, legacy_soulbind::COVENANT_NIGHT_FAE,
                                            cooldown );

    // Fragments of the Elder Antlers: see hunter_t::legacy_trigger_wild_spirits (it doubles the PROC, as upstream).
  }
};

struct trueshot_t : public hunter_spell_t
{
  trueshot_t( hunter_t* p, util::string_view options_str ) : hunter_spell_t( "trueshot", p, p -> talents.trueshot )
  {
    parse_options( options_str );
  }

  void execute() override
  {
    hunter_spell_t::execute();

    // Applying Trueshot directly does not extend an existing Trueshot and resets Unerring Vision stacks.
    p() -> buffs.trueshot -> expire();
    p() -> buffs.trueshot -> trigger();

    // BracketSim legacy compatibility: Eagletalon's True Focus lengthens
    // Trueshot and cheapens everything cast inside it.
    if ( p()->shadowlands_legacy.eagletalons_true_focus )
    {
      p()->buffs.trueshot->extend_duration(
          timespan_t::from_millis( p()->find_spell( 336849 )->effectN( 2 ).base_value() ) );
      p()->buffs.legacy_eagletalons_true_focus->trigger(
          1, buff_t::DEFAULT_VALUE(), 1.0, p()->buffs.trueshot->remains() );
    }
    
    if ( p()->talents.withering_fire.ok() )
    {
      p()->buffs.withering_fire->trigger( p()->buffs.trueshot->data().duration() );
      p()->trigger_deathblow( true );
    }

    if ( p()->talents.wailing_dead.ok() )
    {
      p()->pets.dark_minion.spawn( p()->talents.corpsecaller_minion_summon->duration() );
      p()->buffs.wailing_arrow->trigger();
    }

    if ( p()->talents.feathered_frenzy.ok() )
      p()->trigger_eagles_mark( target, p()->talents.sentinel.ok(), true );

    if ( p()->talents.moonlight_chakram.ok() )
      p()->buffs.moonlight_chakram->trigger();
  }
};

// Volley ===========================================================================

struct volley_t : public hunter_spell_t
{
  struct damage_t final : hunter_ranged_attack_t
  {
    struct salvo {
      attacks::explosive_shot_background_t* explosive_shot = nullptr;
      int targets = 0;
    } salvo;

    damage_t( util::string_view n, hunter_t* p ) : hunter_ranged_attack_t( n, p, p -> talents.volley_dmg )
    {
      aoe = -1;
      background = dual = ground_aoe = true;

      // 2026-10-14: Volley's damage is not buffed by Unnatural Causes, despite spelldata suggesting so.
      if ( p->bugs )
      {
        affected_by.unnatural_causes.direct = as<uint8_t>( 0 );
      }

      if ( p->talents.salvo.ok() )
      {
        salvo.targets = as<int>( p->talents.salvo->effectN( 1 ).base_value() );
        salvo.explosive_shot = p->get_background_action<attacks::explosive_shot_background_t>( "explosive_shot" );
      }
    }

    void execute() override
    {
      hunter_ranged_attack_t::execute();

      p()->cooldowns.salvo->start();
    }

    void impact( action_state_t* s ) override
    {
      hunter_ranged_attack_t::impact( s );

      if ( s->chain_target < salvo.targets && p()->cooldowns.salvo->up() )
      {
        salvo.explosive_shot->execute_on_target( s->target );
        if ( p()->talents.tactical_reload.ok() && s->chain_target == 0 )
        {
          p()->buffs.lock_and_load->trigger();
        }
      }
    }
  };

  damage_t* damage;
  timespan_t tick_duration;

  volley_t( hunter_t* p, util::string_view options_str ) : hunter_spell_t( "volley", p, p->talents.volley ),
    damage( p->get_background_action<damage_t>( "volley_damage" ) ),
    tick_duration( data().duration() )
  {
    parse_options( options_str );

    // disable automatic generation of the dot from spell data
    dot_duration = 0_ms;

    may_hit = false;
    damage -> stats = stats;
  }

  void execute() override
  {
    hunter_spell_t::execute();

    p() -> buffs.volley -> trigger( tick_duration );
    p() -> buffs.trick_shots -> trigger( tick_duration );

    p() -> state.current_volley = 
      make_event<ground_aoe_event_t>( *sim, player, ground_aoe_params_t()
        .target( execute_state -> target )
        .duration( tick_duration )
        .pulse_time( data().effectN( 2 ).period() )
        .action( damage )
        .state_callback( [ this ]( ground_aoe_params_t::state_type type, ground_aoe_event_t* event ) {
          switch ( type )
            {
              case ground_aoe_params_t::EVENT_CREATED:
                p() -> state.current_volley = event;
                break;
              case ground_aoe_params_t::EVENT_STOPPED:
              {
                p()->state.current_volley = nullptr;
                break;
              }
              default:
                break;
            }
        } )
      );
  }
};

//==============================
// Survival spells
//==============================

// Wildfire Bomb ==============================================================

struct wildfire_bomb_base_t : public hunter_ranged_attack_t
{
  // Legacy Azerite: Wildfire Cluster
  struct legacy_wildfire_cluster_t : public hunter_ranged_attack_t
  {
    legacy_wildfire_cluster_t( util::string_view n, hunter_t* p ) :
      hunter_ranged_attack_t( n, p, p->find_spell( 272745 ) )
    {
      background  = true;
      aoe         = -1;
      base_dd_min = base_dd_max = p->legacy_azerite.wildfire_cluster.value( 1 );
    }
  };

  struct bomb_damage_t : public hunter_ranged_attack_t
  {
    struct bomb_dot_t final : public hunter_spell_t
    {
      bomb_dot_t( util::string_view n, hunter_t* p ) :
        hunter_spell_t( n, p, p->talents.shrapnel_bomb.ok() ? p->talents.shrapnel_bomb_bleed : p->talents.wildfire_bomb_dot )
      {
        background = dual = true;
      }

      double composite_ta_multiplier( const action_state_t* s ) const override
      {
        double am = hunter_spell_t::composite_ta_multiplier( s );

        int targets = s->n_targets; 
        if ( s->chain_target > 0 && as<double>( targets ) > reduced_aoe_targets )
          am *= std::sqrt( reduced_aoe_targets / std::min( sim->max_aoe_enemies, targets ) );

        if ( s->chain_target == 0 )
          am *= 1.0 + p()->talents.wildfire_bomb->effectN( 3 ).percent();

        return am;
      }
    };

    bomb_dot_t* bomb_dot;

    bomb_damage_t( util::string_view n, hunter_t* p, wildfire_bomb_base_t* a ) : hunter_ranged_attack_t( n, p, p->talents.wildfire_bomb_dmg ),
      bomb_dot( p->get_background_action<bomb_dot_t>( p->talents.shrapnel_bomb.ok() ? "wildfire_bomb_bleed" : "wildfire_bomb_dot" ) )
    {
      background = dual = true;

      // 2026-02-11: Wildfire Bomb's direct damage is not buffed by Unnatural Causes in game, despite being in spell data
      if ( p->bugs )
      {
        affected_by.unnatural_causes.direct = as<uint8_t>( 0 );
      }

      aoe = -1;
      reduced_aoe_targets = p -> talents.wildfire_bomb -> effectN( 2 ).base_value();
      full_amount_targets = 1;
      radius = 5; // XXX: It's actually a circle + cone, but we sadly can't really model that

      bomb_dot->reduced_aoe_targets = reduced_aoe_targets;
      bomb_dot->aoe                 = aoe;
      bomb_dot->radius              = radius;

      a->add_child( this );
      a->add_child( bomb_dot );
    }

    void execute() override
    {
      hunter_ranged_attack_t::execute();

      if ( p()->talents.wildfire_imbuement.ok() && p()->rppm.wildfire_imbuement->trigger() )
      {
        p()->buffs.wildfire_imbuement->trigger();
      }

      if ( num_targets_hit > 0 )
      {
        // Dot applies to all of the same targets hit by the main explosion
        bomb_dot->target                    = target;
        bomb_dot->target_cache.list         = target_cache.list;
        bomb_dot->target_cache.is_valid     = true;
        bomb_dot->execute();
      }

      if ( p()->talents.shrapnel_bomb.ok() )
      {
        p()->buffs.shrapnel_bomb->trigger();
      }

      // BracketSim legacy compatibility: Flame Infusion (conduit 252) is spent
      // by the bomb it empowered. The multiplier is applied per stack in
      // composite_da_multiplier below and comes off here.
      p()->buffs.legacy_flame_infusion->expire();
    }

    void impact( action_state_t* s ) override
    {
      hunter_ranged_attack_t::impact( s );

      auto target_data = td( s->target );

      if ( target_data->debuffs.sentinels_mark->check() )
      {
        target_data->debuffs.sentinels_mark->expire();
        p()->trigger_lunar_storm( s->target );
      }

      if ( s->chain_target < p()->talents.lethal_calibration->effectN( 2 ).base_value() )
        p()->cooldowns.boomstick->adjust( -p()->talents.lethal_calibration->effectN( 1 ).time_value() );
    }

    double composite_da_multiplier( const action_state_t* s ) const override
    {
      double am = hunter_ranged_attack_t::composite_da_multiplier( s );

      if ( s->chain_target == 0 )
      {
        am *= 1.0 + p()->talents.wildfire_bomb->effectN( 3 ).percent();
        am *= 1 + p()->talents.sharpened_fangs->effectN( 2 ).percent();
      }

      // BracketSim legacy compatibility: Flame Infusion (conduit 252) raises
      // the bomb's DIRECT damage per stack, which is where Shadowlands read it
      // too - the dot is untouched. Every target, not just the first, the same
      // way the buff applied in Shadowlands.
      am *= 1.0 + p()->buffs.legacy_flame_infusion->check_stack_value();

      return am;
    }
  };

  // BracketSim legacy compatibility: the SHADOWLANDS runeforge Wildfire Cluster
  // (7015). It shares a name with the BfA azerite trait above and is a
  // different power: 336899 for the damage, 336895 effect 2 for where the AoE
  // starts falling off, against the azerite trait's 272745 and a flat value.
  // Both can be on the same hunter, so this is a second action rather than a
  // branch inside the first.
  struct legacy_sl_wildfire_cluster_t : public hunter_ranged_attack_t
  {
    legacy_sl_wildfire_cluster_t( util::string_view n, hunter_t* p ) :
      hunter_ranged_attack_t( n, p, p->find_spell( 336899 ) )
    {
      background          = true;
      aoe                 = -1;
      reduced_aoe_targets = p->find_spell( 336895 )->effectN( 2 ).base_value();
    }
  };

  legacy_wildfire_cluster_t* legacy_wildfire_cluster = nullptr;
  legacy_sl_wildfire_cluster_t* legacy_sl_wildfire_cluster = nullptr;

  wildfire_bomb_base_t( hunter_t* p, const spell_data_t* s = spell_data_t::nil() ) : hunter_ranged_attack_t( "wildfire_bomb", p, s )
  {
    may_miss = false;
    school = SCHOOL_FIRE; // for report coloring
    harmful = false;

    impact_action = p->get_background_action<bomb_damage_t>( "wildfire_bomb_damage", this );

    // Legacy Azerite: Wildfire Cluster
    if ( p->legacy_azerite.wildfire_cluster.ok() )
    {
      legacy_wildfire_cluster =
          p->get_background_action<legacy_wildfire_cluster_t>( "legacy_wildfire_cluster" );
      add_child( legacy_wildfire_cluster );
    }

    // BracketSim legacy compatibility: the Shadowlands runeforge of the same
    // name. Its flag was assigned and never read until now.
    if ( p->shadowlands_legacy.wildfire_cluster )
    {
      legacy_sl_wildfire_cluster =
          p->get_background_action<legacy_sl_wildfire_cluster_t>( "wildfire_cluster" );
      add_child( legacy_sl_wildfire_cluster );
    }
  }

  void execute() override
  {
    hunter_ranged_attack_t::execute();

    if ( legacy_wildfire_cluster )
      legacy_wildfire_cluster->execute_on_target( target );

    // 25 Nov 2026 audit #31: "a cluster of bombs, each exploding" - 3 executions per Wildfire Bomb (9.2.7
    // sc_hunter.cpp:5608-5613).
    if ( legacy_sl_wildfire_cluster )
      for ( int i = 0; i < 3; i++ )
        legacy_sl_wildfire_cluster->execute_on_target( target );
  }
};

struct wildfire_bomb_t: public wildfire_bomb_base_t
{
  struct
  {
    timespan_t extension = 0_s;
    timespan_t cap = 0_s;
  } fury_of_the_wyvern;

  wildfire_bomb_t( hunter_t* p, util::string_view options_str ) : wildfire_bomb_base_t( p, p->talents.wildfire_bomb )
  {
    parse_options( options_str );

    if ( p->talents.fury_of_the_wyvern.ok() )
    {
      fury_of_the_wyvern.extension = p->talents.fury_of_the_wyvern->effectN( 3 ).time_value();
      fury_of_the_wyvern.cap = timespan_t::from_seconds( p->talents.fury_of_the_wyvern->effectN( 5 ).base_value() );
    }
  }

  timespan_t travel_time() const override
  {
    if ( is_precombat )
      return timespan_t::from_millis( 0 );

    return wildfire_bomb_base_t::travel_time();
  }

  void execute() override
  {
    // Tip of the Spear is decremented in execute() so run here
    if ( p()->tier_set.mid_s1_sv_4pc.ok() && p()->buffs.tip_of_the_spear->check() )
      if ( auto pet = p()->pets.main; pet && pet->actions.strike_as_one )
        pet->actions.strike_as_one->execute_on_target( target );

    wildfire_bomb_base_t::execute();

    if ( p()->buffs.wyverns_cry->check() && p()->state.fury_of_the_wyvern_extension < fury_of_the_wyvern.cap )
    {
      p()->buffs.wyverns_cry->extend_duration( fury_of_the_wyvern.extension );
      p()->state.fury_of_the_wyvern_extension += fury_of_the_wyvern.extension;
      p()->state.fury_of_the_wyvern_extendable = p()->state.fury_of_the_wyvern_extension < fury_of_the_wyvern.cap;
    }
  }

  double recharge_rate_multiplier( const cooldown_t& cd ) const override
  {
    double m = wildfire_bomb_base_t::recharge_rate_multiplier( cd );

    if ( p()->buffs.grenade_juggler->check() )
    {
      m /= 1.0 + p()->talents.grenade_juggler_buff->effectN( 1 ).percent();
    }

    return m;
  }
};

// Aspect of the Eagle ======================================================

struct aspect_of_the_eagle_t: public hunter_spell_t
{
  aspect_of_the_eagle_t( hunter_t* p, util::string_view options_str ):
    hunter_spell_t( "aspect_of_the_eagle", p, p->specs.aspect_of_the_eagle )
  {
    parse_options( options_str );

    harmful = false;
  }

  void execute() override
  {
    hunter_spell_t::execute();

    p()->buffs.aspect_of_the_eagle->trigger();
  }
};

} // end namespace spells

namespace actions {

// Auto attack =======================================================================

struct auto_attack_t: public action_t
{
  auto_attack_t( hunter_t* p, util::string_view options_str ) :
    action_t( ACTION_OTHER, "auto_attack", p )
  {
    parse_options( options_str );

    ignore_false_positive = true;
    trigger_gcd = 0_ms;

  #ifdef NDEBUG
    assert( p->main_hand_weapon.type != WEAPON_NONE );
  #endif

    if ( p->main_hand_weapon.group() == WEAPON_RANGED )
    {
      if ( p->talents.bleak_arrows.ok() )
        p->main_hand_attack = new attacks::bleak_arrows_t( p );
      else
        p->main_hand_attack = new attacks::auto_shot_t( p );
    }
    else
    {
      p->main_hand_attack                    = new attacks::melee_t( "auto_attack_mh", p );
      p->main_hand_attack->weapon            = &( p->main_hand_weapon );
      p->main_hand_attack->base_execute_time = p->main_hand_weapon.swing_time;

      if ( p->off_hand_weapon.type != WEAPON_NONE )
      {
        p->off_hand_attack                    = new attacks::melee_t( "auto_attack_oh", p );
        p->off_hand_attack->weapon            = &( p->off_hand_weapon );
        p->off_hand_attack->base_execute_time = p->off_hand_weapon.swing_time;
        p->off_hand_attack->id                = 1;
      }

      range = 5;
    }
  }

  void execute() override
  {
    player->main_hand_attack->schedule_execute();

    // 2026-01-24: Sync swings by default, with more log data maybe add some delay for accuracy.
    if ( player->off_hand_attack )
      player->off_hand_attack->schedule_execute();
  }

  bool ready() override
  {
    if ( player->is_moving() && !usable_moving() )
      return false;

    return player->main_hand_attack->execute_event == nullptr; // not swinging
  }
};

} // end namespace actions

hunter_td_t::hunter_td_t( player_t* t, hunter_t* p ) : actor_target_data_t( t, p ),
  debuffs(),
  dots()
{
  if ( p->talents.aspect_of_the_hydra.ok() )
    hydra_priority = p->rng().range( INT_MAX );

  double outland_venom_value = p->talents.outland_venom_debuff->effectN( 1 ).percent();
  // Legacy Azerite: Steady Aim
  // BracketSim legacy (27 Sep 2026): Death Chakram's debuff, as upstream shadowlands.
  debuffs.legacy_death_chakram = make_buff( *this, "death_chakram", p->find_spell( 325037 ) )
    ->set_default_value_from_effect_type( A_MOD_DAMAGE_FROM_CASTER )
    ->set_cooldown( 0_s );

  debuffs.legacy_steady_aim = make_buff( *this, "legacy_steady_aim", p->find_spell( 277959 ) )
                                  ->set_default_value( p->legacy_azerite.steady_aim.value( 1 ) )
                                  ->set_chance( p->legacy_azerite.steady_aim.ok() ? 1.0 : 0.0 );

  debuffs.outland_venom = make_buff( *this, "outland_venom", p->talents.outland_venom_debuff )
    ->set_default_value( outland_venom_value )
    ->disable_ticking( true );

  debuffs.spotters_mark = make_buff( *this, "spotters_mark", p->specs.spotters_mark_debuff )
    ->set_default_value( p->specs.spotters_mark_debuff->effectN( 1 ).percent() );

  debuffs.spotters_mark_rapid_fire = 
    make_buff( *this, "spotters_mark_rapid_fire", p->talents.spotters_mark_rapid_fire_debuff )
      ->set_default_value_from_effect_type( A_MOD_DAMAGE_FROM_CASTER_SPELLS )
      ->set_chance( p->talents.spotters_mark_rapid_fire_debuff.ok() );

  debuffs.sentinels_mark = make_buff( *this, "sentinels_mark", p->talents.sentinels_mark )
    ->set_default_value_from_effect( p->specialization() == HUNTER_MARKSMANSHIP ? 1 : 2 );
  
  debuffs.blood_fletching = make_buff( *this, "blood_fletching", p->talents.blood_fletching_debuff );

  dots.wildfire_bomb = t->get_dot( p->talents.shrapnel_bomb ? "wildfire_bomb_bleed" : "wildfire_bomb_dot", p );
  dots.twilight_rot = t->get_dot( "twilight_rot", p );
  dots.sanctified_armaments = t->get_dot( "sanctified_armaments", p );
  dots.black_arrow = t -> get_dot( "black_arrow_dot", p );
  dots.barbed_shot = t -> get_dot( "barbed_shot", p );
  dots.explosive_shot = t->get_dot( "explosive_shot", p );

  t -> register_on_demise_callback( p, [this](player_t*) { target_demise(); } );
}

void hunter_td_t::target_demise()
{
  damaged = false;

  // Don't pollute results at the end-of-iteration deaths of everyone
  if ( source -> sim -> event_mgr.canceled )
    return;
}

/**
 * Hunter specific action expression
 *
 * Use this function for expressions which are bound to an action property such as target, cast_time etc.
 * If you need an expression tied to the player itself use the normal hunter_t::create_expression override.
 */
std::unique_ptr<expr_t> hunter_t::create_action_expression ( action_t& action, util::string_view expression_str )
{
  return player_t::create_action_expression( action, expression_str );
}

std::unique_ptr<expr_t> hunter_t::create_expression( util::string_view expression_str )
{
  auto splits = util::string_split<util::string_view>( expression_str, "." );

  if ( splits.size() == 1 && splits[ 0 ] == "max_prio_damage" )
  {
    return std::make_unique<const_expr_t>( expression_str, options.max_prio_damage );
  }
  else if ( splits.size() == 2 && splits[ 0 ] == "tar_trap" )
  {
    if ( splits[ 1 ] == "up" )
      return make_fn_expr( expression_str, [ this ] { return state.tar_trap_aoe != nullptr; } );

    if ( splits[ 1 ] == "remains" )
    {
      return make_fn_expr( expression_str,
        [ this ]() -> timespan_t {
          if ( state.tar_trap_aoe == nullptr )
            return 0_ms;
          return state.tar_trap_aoe -> remains();
        } );
    }
  }
  else if ( splits.size() >= 2 && splits[ 0 ] == "pet" && splits[ 1 ] == "main" &&
            !util::str_compare_ci( options.summon_pet_str, "disabled" ) )
  {
    // fudge the expression to refer to the "main pet"
    splits[ 1 ] = options.summon_pet_str;
    return player_t::create_expression( util::string_join( splits, "." ) );
  }
  else if ( splits.size() > 1 && splits[ 0 ] == "howl_summon" )
  {
    if ( splits.size() == 2 && splits[ 1 ] == "ready" )
    {
      return make_fn_expr( expression_str, [ this ] {
        return buffs.howl_of_the_pack_leader_wyvern->check()
          || buffs.howl_of_the_pack_leader_boar->check()
          || buffs.howl_of_the_pack_leader_bear->check();
      } );
    }
    else if ( splits.size() == 3 )
    {
      if ( splits[ 1 ] == "ready" )
      {
        if ( splits[ 2 ] == "wyvern" )
          return make_fn_expr( expression_str, [ this ] { return buffs.howl_of_the_pack_leader_wyvern->check(); } );
        
        if ( splits[ 2 ] == "boar" )
          return make_fn_expr( expression_str, [ this ] { return buffs.howl_of_the_pack_leader_boar->check(); } );
        
        if ( splits[ 2 ] == "bear" )
          return make_fn_expr( expression_str, [ this ] { return buffs.howl_of_the_pack_leader_bear->check(); } );
      }
      else if ( splits[ 1 ] == "next" )
      {
        if ( splits[ 2 ] == "wyvern" )
          return make_fn_expr( expression_str, [ this ] { return state.howl_of_the_pack_leader_next_beast == howl_of_the_pack_leader_beast::WYVERN; } );
        
        if ( splits[ 2 ] == "boar" )
          return make_fn_expr( expression_str, [ this ] { return state.howl_of_the_pack_leader_next_beast == howl_of_the_pack_leader_beast::BOAR; } );
        
        if ( splits[ 2 ] == "bear" )
          return make_fn_expr( expression_str, [ this ] { return state.howl_of_the_pack_leader_next_beast == howl_of_the_pack_leader_beast::BEAR; } );
      }
    }
  }
  else if ( splits.size() == 1 && splits[ 0 ] == "fury_of_the_wyvern_extendable" )
  {
    return make_fn_expr( expression_str, [ this ] { return state.fury_of_the_wyvern_extendable; } );
  }

  return player_t::create_expression( expression_str );
}

action_t* hunter_t::create_action( util::string_view name, util::string_view options_str )
{
  using namespace attacks;
  using namespace spells;

  // BracketSim legacy compatibility: Shadowlands covenant abilities.
  if ( name == "resonating_arrow" && legacy_covenant.resonating_arrow->ok() )
    return new legacy_resonating_arrow_t( this, options_str );
  if ( name == "flayed_shot" && legacy_covenant.flayed_shot->ok() )
    return new legacy_flayed_shot_t( this, options_str );
  if ( name == "death_chakram" && legacy_covenant.death_chakram->ok() )
    return new legacy_death_chakram_t( this, options_str );
  if ( name == "wild_spirits" && legacy_covenant.wild_spirits->ok() )
    return new legacy_wild_spirits_t( this, options_str );

  if ( name == "aimed_shot"            ) return new             aimed_shot_t( this, options_str );
  if ( name == "aspect_of_the_eagle"   ) return new    aspect_of_the_eagle_t( this, options_str );
  if ( name == "auto_attack"           ) return new   actions::auto_attack_t( this, options_str );
  if ( name == "auto_shot"             ) return new   actions::auto_attack_t( this, options_str );
  if ( name == "barbed_shot"           ) return new            barbed_shot_t( this, options_str );
  if ( name == "bestial_wrath"         ) return new          bestial_wrath_t( this, options_str );
  if ( name == "black_arrow"           ) return new            black_arrow_t( this, options_str );
  if ( name == "cobra_shot"            ) return new             cobra_shot_t( this, options_str );
  if ( name == "counter_shot"          ) return new           counter_shot_t( this, options_str );
  if ( name == "explosive_shot"        ) return new         explosive_shot_t( this, options_str );
  if ( name == "freezing_trap"         ) return new          freezing_trap_t( this, options_str );
  if ( name == "boomstick"             ) return new              boomstick_t( this, options_str );
  if ( name == "harpoon"               ) return new                harpoon_t( this, options_str );
  if ( name == "hatchet_toss"          ) return new           hatchet_toss_t( this, options_str );
  if ( name == "harriers_cry"          ) return new           harriers_cry_t( this, options_str );
  if ( name == "moonlight_chakram"     ) return new      moonlight_chakram_t( this, options_str );
  if ( name == "multishot"             ) return new              multishot_t( this, options_str );
  if ( name == "muzzle"                ) return new                 muzzle_t( this, options_str );
  if ( name == "rapid_fire"            ) return new             rapid_fire_t( this, options_str );
  if ( name == "raptor_strike"         ) return new           raptor_strike_t( this, options_str );
  if ( name == "raptor_strike_eagle"   ) return new     raptor_strike_eagle_t( this, options_str );
  if ( name == "steady_shot"           ) return new            steady_shot_t( this, options_str );
  if ( name == "summon_pet"            ) return new             summon_pet_t( this, options_str );
  if ( name == "call_pet_1"            ) return new             summon_pet_t( this, options_str );
  if ( name == "takedown"              ) return new               takedown_t( this, options_str );
  if ( name == "tar_trap"              ) return new               tar_trap_t( this, options_str );
  if ( name == "flare"                 ) return new           legacy_flare_t( this, options_str );
  if ( name == "trueshot"              ) return new               trueshot_t( this, options_str );
  if ( name == "volley"                ) return new                 volley_t( this, options_str );
  if ( name == "wailing_arrow"         ) return new          wailing_arrow_t( this, options_str );
  if ( name == "wild_thrash"           ) return new            wild_thrash_t( this, options_str );
  if ( name == "wildfire_bomb"         ) return new          wildfire_bomb_t( this, options_str );

  // Blizzard refers to Cobra Shot as Arcane Shot in their Assisted Combat system. 
  // We should consider if we want to do the same in the APL where we only allow 'arcane_shot' to be used for both spells.
  if ( name == "arcane_shot" )
  {
    if ( talents.cobra_shot.ok() )
      return new cobra_shot_t( this, options_str );
    else
      return new arcane_shot_t( this, options_str );
  }

  if ( name == "kill_shot" )
  {
    if ( !talents.black_arrow.ok() || specialization() == HUNTER_MARKSMANSHIP )
      return new kill_shot_t( this, options_str );
    else
      return new black_arrow_t( this, options_str );
  }

  if ( name == "kill_command" )
  {
    if ( specialization() == HUNTER_BEAST_MASTERY )
      return new kill_command_t( this, options_str, talents.kill_command_bm_player );
    if ( specialization()  == HUNTER_SURVIVAL )
      return new kill_command_t( this, options_str, talents.kill_command_sv_player );
  }

  return player_t::create_action( name, options_str );
}

pet_t* hunter_t::create_pet( util::string_view pet_name, util::string_view pet_type )
{
  using namespace pets;

  pet_t* p = find_pet( pet_name );

  if ( p )
    return p;

  pet_e type = util::parse_pet_type( pet_type );
  if ( type > PET_NONE && type < PET_HUNTER )
    return new pets::hunter_main_pet_t( this, pet_name, type );

  if ( !pet_type.empty() )
  {
    throw sc_invalid_player_argument( fmt::format( "Pet '{}' has unknown type '{}'.", pet_name, pet_type ) );
  }

  return nullptr;
}

void hunter_t::create_pets()
{
  if ( !util::str_compare_ci( options.summon_pet_str, "disabled" ) )
    create_pet( options.summon_pet_str, options.summon_pet_str );

  if ( talents.animal_companion.ok() )
    pets.animal_companion = new pets::animal_companion_t( this );
}

void hunter_t::init()
{
  player_t::init();
}

double hunter_t::resource_loss( resource_e resource_type, double amount, gain_t* g, action_t* a )
{
  double loss = player_t::resource_loss(resource_type, amount, g, a);

  return loss;
}

void hunter_t::init_spells()
{
  player_t::init_spells();

  // BracketSim legacy compatibility: Battle for Azeroth Azerite traits.
  legacy_azerite.blur_of_talons      = find_azerite_spell( "Blur of Talons" );

  // BracketSim legacy compatibility: Shadowlands runeforge legendaries, keyed
  // off the bonus id the original legendary item carried.
  auto legacy = [ this ]( int bonus_id ) {
    return shadowlands_legacy.legacy_shadowlands_enabled &&
           range::any_of( items, [ bonus_id ]( const item_t& item ) {
             return range::contains( item.parsed.bonus_id, bonus_id );
           } );
  };

  shadowlands_legacy.call_of_the_wild                  = legacy( 7003 );
  shadowlands_legacy.dire_command                      = legacy( 7007 );
  shadowlands_legacy.serpentstalkers_trickery          = legacy( 7013 );
  shadowlands_legacy.eagletalons_true_focus            = legacy( 7011 );
  shadowlands_legacy.flamewakers_cobra_sting           = legacy( 7008 );
  shadowlands_legacy.nesingwarys_apparatus             = legacy( 7004 );
  shadowlands_legacy.qapla_eredun_war_order            = legacy( 7009 );
  shadowlands_legacy.rylakstalkers_confounding_strikes = legacy( 7016 );
  shadowlands_legacy.rylakstalkers_piercing_fangs      = legacy( 7010 );
  shadowlands_legacy.secrets_of_the_unblinking_vigil   = legacy( 7014 );
  shadowlands_legacy.soulforge_embers                  = legacy( 7005 );
  shadowlands_legacy.surging_shots                     = legacy( 7012 );
  shadowlands_legacy.wildfire_cluster                  = legacy( 7015 );
  // BracketSim legacy compatibility: Unity (bonus 8122), the 9.2 legendary whose
  // effect is whichever covenant legendary matches the covenant you are in. A
  // real Unity item carries 8122 and NOT the legendary's own bonus id, so a
  // power keyed only off its own id misses every Unity wearer. Both routes are
  // checked here, and Unity opens only the one door its covenant names.
  auto legacy_unity = [ & ]( int bonus_id, std::string_view covenant_name )
  {
    return legacy( bonus_id ) ||
           ( shadowlands_legacy.legacy_shadowlands_enabled && legacy_bonus_worn( 8122 ) && util::str_compare_ci( legacy_covenant.chosen, covenant_name ) );
  };

  shadowlands_legacy.bag_of_munitions                  = legacy_unity( 7715, "necrolord" );
  shadowlands_legacy.elder_antlers                     = legacy_unity( 7716, "night_fae" );
  shadowlands_legacy.pact_of_the_soulstalkers          = legacy_unity( 7714, "kyrian" );
  shadowlands_legacy.pouch_of_razor_fragments          = legacy_unity( 7717, "venthyr" );

  // BracketSim legacy compatibility: Shadowlands covenant abilities.
  auto covenant = [ this ]( std::string_view name, unsigned id ) {
    return ( shadowlands_legacy.legacy_shadowlands_enabled &&
             util::str_compare_ci( legacy_covenant.chosen, name ) )
               ? find_spell( id )
               : spell_data_t::not_found();
  };

  legacy_covenant.resonating_arrow = covenant( "kyrian", 308491 );
  legacy_covenant.flayed_shot      = covenant( "venthyr", 324149 );
  legacy_covenant.death_chakram    = covenant( "necrolord", 325028 );
  legacy_covenant.wild_spirits     = covenant( "night_fae", 328231 );

  // BracketSim legacy compatibility: report the covenant abilities this
  // actor can cast, so player_t::init_actions() can put them into the
  // rotation. SimulationCraft's own action lists never press them.
  if ( legacy_covenant.resonating_arrow->ok() )
    legacy_apl_actions.emplace_back( "resonating_arrow" );
  if ( legacy_covenant.flayed_shot->ok() )
    legacy_apl_actions.emplace_back( "flayed_shot" );
  if ( legacy_covenant.death_chakram->ok() )
    legacy_apl_actions.emplace_back( "death_chakram" );
  if ( legacy_covenant.wild_spirits->ok() )
    legacy_apl_actions.emplace_back( "wild_spirits" );

  // BracketSim legacy compatibility: the two trap legendaries are NOT given traps in the rotation (7 Oct 2026, measured
  // same seed at 60). Nesingwary's Focus does not pay for Tar Trap's global cooldown (Beast Mastery -1.99%, Survival
  // -0.08%); Soulforge Embers' burn (Shadowlands' Attack Power coefficient) does not pay for Tar Trap + Flare's
  // (Beast Mastery -3.8%, Marksmanship -4.3%, Survival -5.0%, 3 targets -1.5%). Both work when a list throws them.

  legacy_conduits.parse();
  legacy_conduits.drop_talent_duplicates( [ this ]( util::string_view n ) { return legacy_talent_taken( n ); } );

  legacy_azerite.dance_of_death      = find_azerite_spell( "Dance of Death" );
  legacy_azerite.dire_consequences   = find_azerite_spell( "Dire Consequences" );
  legacy_azerite.feeding_frenzy      = find_azerite_spell( "Feeding Frenzy" );
  legacy_azerite.focused_fire        = find_azerite_spell( "Focused Fire" );
  legacy_azerite.haze_of_rage        = find_azerite_spell( "Haze of Rage" );
  legacy_azerite.in_the_rhythm       = find_azerite_spell( "In The Rhythm" );
  legacy_azerite.latent_poison       = find_azerite_spell( "Latent Poison" );
  legacy_azerite.primal_instincts    = find_azerite_spell( "Primal Instincts" );
  legacy_azerite.primeval_intuition  = find_azerite_spell( "Primeval Intuition" );
  legacy_azerite.rapid_reload        = find_azerite_spell( "Rapid Reload" );
  legacy_azerite.serrated_jaws       = find_azerite_spell( "Serrated Jaws" );
  legacy_azerite.steady_aim          = find_azerite_spell( "Steady Aim" );
  legacy_azerite.surging_shots       = find_azerite_spell( "Surging Shots" );
  legacy_azerite.unerring_vision     = find_azerite_spell( "Unerring Vision" );
  legacy_azerite.venomous_fangs      = find_azerite_spell( "Venomous Fangs" );
  legacy_azerite.wilderness_survival = find_azerite_spell( "Wilderness Survival" );
  legacy_azerite.wildfire_cluster    = find_azerite_spell( "Wildfire Cluster" );

  // Hunter Tree
  talents.combat_experience                 = find_talent_spell( talent_tree::CLASS, "Combat Experience" );

  talents.precision_strikes                 = find_talent_spell( talent_tree::CLASS, "Precision Strikes" );
  talents.counter_shot                      = find_talent_spell( talent_tree::CLASS, "Counter Shot" );
  talents.muzzle                            = find_talent_spell( talent_tree::CLASS, "Muzzle" );
  talents.serrated_tips                     = find_talent_spell( talent_tree::CLASS, "Serrated Tips" );

  talents.trigger_finger                    = find_talent_spell( talent_tree::CLASS, "Trigger Finger" );
  talents.tar_trap                          = find_talent_spell( talent_tree::CLASS, "Tar Trap" );
  talents.touch_of_grass                    = find_talent_spell( talent_tree::CLASS, "Touch of Grass" );

  talents.specialized_arsenal               = find_talent_spell( talent_tree::CLASS, "Specialized Arsenal" );

  talents.keen_eyesight                     = find_talent_spell( talent_tree::CLASS, "Keen Eyesight" );

  talents.unnatural_causes                  = find_talent_spell( talent_tree::CLASS, "Unnatural Causes" );
  talents.unnatural_causes_debuff           = talents.unnatural_causes.ok() ? find_spell( 459529 ) : spell_data_t::not_found();

  talents.blackrock_munitions               = find_talent_spell( talent_tree::CLASS, "Blackrock Munitions" );
  talents.born_to_be_wild                   = find_talent_spell( talent_tree::CLASS, "Born To Be Wild" );
  talents.improved_traps                    = find_talent_spell( talent_tree::CLASS, "Improved Traps" );
  
  // Beast Mastery Tree
  if ( specialization() == HUNTER_BEAST_MASTERY )
  {
    talents.kill_command_bm_player            = find_talent_spell( talent_tree::SPECIALIZATION, "Kill Command", HUNTER_BEAST_MASTERY );
    talents.kill_command_bm_pet               = talents.kill_command_bm_player.ok() ? find_spell( 83381 ) : spell_data_t::not_found();

    talents.animal_companion                  = find_talent_spell( talent_tree::SPECIALIZATION, "Animal Companion", HUNTER_BEAST_MASTERY );
    talents.solitary_companion                = find_talent_spell( talent_tree::SPECIALIZATION, "Solitary Companion", HUNTER_BEAST_MASTERY );
    talents.barbed_shot                       = find_talent_spell( talent_tree::SPECIALIZATION, "Barbed Shot", HUNTER_BEAST_MASTERY );
    talents.barbed_shot_buff                  = talents.barbed_shot.ok() ? find_spell( 246152 ) : spell_data_t::not_found();

    talents.alpha_predator                    = find_talent_spell( talent_tree::SPECIALIZATION, "Alpha Predator", HUNTER_BEAST_MASTERY );
    talents.dire_beast                        = find_talent_spell( talent_tree::SPECIALIZATION, "Dire Beast", HUNTER_BEAST_MASTERY );
    talents.stomp                             = find_talent_spell( talent_tree::SPECIALIZATION, "Stomp", HUNTER_BEAST_MASTERY );
    talents.stomp_dmg                         = find_spell( 201754 );
    talents.war_orders                        = find_talent_spell( talent_tree::SPECIALIZATION, "War Orders", HUNTER_BEAST_MASTERY );

    talents.wild_thrash_player                = find_talent_spell( talent_tree::SPECIALIZATION, "Wild Thrash", HUNTER_BEAST_MASTERY );
    talents.wild_thrash_pet                   = talents.wild_thrash_player.ok() ? find_spell( 1264355 ) : spell_data_t::not_found();
    talents.bestial_wrath                     = find_talent_spell( talent_tree::SPECIALIZATION, "Bestial Wrath", HUNTER_BEAST_MASTERY );
    talents.cobra_shot                        = find_talent_spell( talent_tree::SPECIALIZATION, "Cobra Shot", HUNTER_BEAST_MASTERY );
    talents.cobra_shot_data                   = find_spell( 193455 );

    talents.beast_cleave                      = find_talent_spell( talent_tree::SPECIALIZATION, "Beast Cleave", HUNTER_BEAST_MASTERY );
    talents.scent_of_blood                    = find_talent_spell( talent_tree::SPECIALIZATION, "Scent of Blood", HUNTER_BEAST_MASTERY );
    talents.thundering_hooves                 = find_talent_spell( talent_tree::SPECIALIZATION, "Thundering Hooves", HUNTER_BEAST_MASTERY );
    talents.go_for_the_throat                 = find_talent_spell( talent_tree::SPECIALIZATION, "Go for the Throat", HUNTER_BEAST_MASTERY );

    talents.laceration                        = find_talent_spell( talent_tree::SPECIALIZATION, "Laceration", HUNTER_BEAST_MASTERY );
    talents.laceration_driver                 = talents.laceration.ok() ? find_spell( 459555 ) : spell_data_t::not_found();
    talents.laceration_bleed                  = talents.laceration.ok() ? find_spell( 459560 ) : spell_data_t::not_found();
    talents.kill_cleave                       = find_talent_spell( talent_tree::SPECIALIZATION, "Kill Cleave", HUNTER_BEAST_MASTERY );
    talents.training_expert                   = find_talent_spell( talent_tree::SPECIALIZATION, "Training Expert", HUNTER_BEAST_MASTERY );
    talents.the_beast_within                  = find_talent_spell( talent_tree::SPECIALIZATION, "The Beast Within", HUNTER_BEAST_MASTERY );
    talents.thrill_of_the_hunt                = find_talent_spell( talent_tree::SPECIALIZATION, "Thrill of the Hunt", HUNTER_BEAST_MASTERY );
    talents.pack_tactics                      = find_talent_spell( talent_tree::SPECIALIZATION, "Pack Tactics", HUNTER_BEAST_MASTERY );
    talents.pack_tactics_energize             = talents.pack_tactics.ok() ? find_spell( 1282660 ) : spell_data_t::not_found();
    talents.barbed_scales                     = find_talent_spell( talent_tree::SPECIALIZATION, "Barbed Scales", HUNTER_BEAST_MASTERY );

    talents.aspect_of_the_beast               = find_talent_spell( talent_tree::SPECIALIZATION, "Aspect of the Beast", HUNTER_BEAST_MASTERY );
    talents.dire_cleave                       = find_talent_spell( talent_tree::SPECIALIZATION, "Dire Cleave", HUNTER_BEAST_MASTERY );
    talents.dire_command                      = find_talent_spell( talent_tree::SPECIALIZATION, "Dire Command", HUNTER_BEAST_MASTERY );
    talents.jagged_wounds                     = find_talent_spell( talent_tree::SPECIALIZATION, "Jagged Wounds", HUNTER_BEAST_MASTERY );
    talents.serpentine_strikes                = find_talent_spell( talent_tree::SPECIALIZATION, "Serpentine Strikes", HUNTER_BEAST_MASTERY );
    talents.serpentine_strikes_energize       = talents.serpentine_strikes.ok() ? find_spell( 1282710 ) : spell_data_t::not_found();
    talents.snakeskin_quiver                  = find_talent_spell( talent_tree::SPECIALIZATION, "Snakeskin Quiver", HUNTER_BEAST_MASTERY );
    talents.cobra_senses                      = find_talent_spell( talent_tree::SPECIALIZATION, "Cobra Senses", HUNTER_BEAST_MASTERY );

    talents.dire_frenzy                       = find_talent_spell( talent_tree::SPECIALIZATION, "Dire Frenzy", HUNTER_BEAST_MASTERY );
    talents.frenzy                            = find_talent_spell( talent_tree::SPECIALIZATION, "Frenzy", HUNTER_BEAST_MASTERY );
    talents.killer_instinct                   = find_talent_spell( talent_tree::SPECIALIZATION, "Killer Instinct", HUNTER_BEAST_MASTERY );

    talents.brutal_companion                  = find_talent_spell( talent_tree::SPECIALIZATION, "Brutal Companion", HUNTER_BEAST_MASTERY );
    talents.huntmasters_call                  = find_talent_spell( talent_tree::SPECIALIZATION, "Huntmaster's Call", HUNTER_BEAST_MASTERY );
    talents.razor_sharp                       = find_talent_spell( talent_tree::SPECIALIZATION, "Razor Sharp", HUNTER_BEAST_MASTERY );
    talents.bloodshed                         = find_talent_spell( talent_tree::SPECIALIZATION, "Bloodshed", HUNTER_BEAST_MASTERY );
    talents.bloodshed_dot                     = talents.bloodshed.ok() ? find_spell( 321538 ) : spell_data_t::not_found();
    talents.savagery_bm                       = find_talent_spell( talent_tree::SPECIALIZATION, "Savagery", HUNTER_BEAST_MASTERY );
    talents.killer_cobra                      = find_talent_spell( talent_tree::SPECIALIZATION, "Killer Cobra", HUNTER_BEAST_MASTERY );
    talents.master_handler                    = find_talent_spell( talent_tree::SPECIALIZATION, "Master Handler", HUNTER_BEAST_MASTERY );

    talents.wildspeaker                       = find_talent_spell( talent_tree::SPECIALIZATION, "Wildspeaker", HUNTER_BEAST_MASTERY );
    talents.wildspeaker_bestial_wrath         = talents.wildspeaker.ok() ? find_spell( 1235388 ) : spell_data_t::not_found();
    talents.wildspeaker_kill_command          = talents.wildspeaker.ok() ? find_spell( 1232922 ) : spell_data_t::not_found();
    talents.bloody_frenzy                     = find_talent_spell( talent_tree::SPECIALIZATION, "Bloody Frenzy", HUNTER_BEAST_MASTERY );
    talents.bloody_frenzy_buff                = talents.bloody_frenzy.ok() ? find_spell( 1265063 ) : spell_data_t::not_found();
    talents.piercing_fangs                    = find_talent_spell( talent_tree::SPECIALIZATION, "Piercing Fangs", HUNTER_BEAST_MASTERY );

    talents.natures_ally_1                    = find_talent_spell( talent_tree::SPECIALIZATION, "Nature's Ally", 1 );
    talents.natures_ally_1_summon             = talents.natures_ally_1.ok() ? find_spell( 1282474 ) : spell_data_t::not_found();
    talents.natures_ally_2                    = find_talent_spell( talent_tree::SPECIALIZATION, "Nature's Ally", 2 );
    talents.natures_ally_3                    = find_talent_spell( talent_tree::SPECIALIZATION, "Nature's Ally", 3 );
    talents.natures_ally_3_buff               = talents.natures_ally_3.ok() ? find_spell( 1276720 ) : spell_data_t::not_found();
  }

  // Marksmanship Tree
  if ( specialization() == HUNTER_MARKSMANSHIP )
  {
    specs.multishot                           = find_specialization_spell( "Multi-Shot" );
    specs.spotters_mark_data                  = find_specialization_spell( "Spotter's Mark" );
    specs.spotters_mark_debuff                = specs.spotters_mark_data.ok() ? find_spell( 466872 ) : spell_data_t::not_found();

    talents.aimed_shot                        = find_talent_spell( talent_tree::SPECIALIZATION, "Aimed Shot", HUNTER_MARKSMANSHIP );

    talents.rapid_fire                        = find_talent_spell( talent_tree::SPECIALIZATION, "Rapid Fire", HUNTER_MARKSMANSHIP );
    talents.rapid_fire_tick                   = talents.rapid_fire.ok() ? find_spell( 257045 ) : spell_data_t::not_found();
    talents.rapid_fire_energize               = talents.rapid_fire.ok() ? find_spell( 263585 ) : spell_data_t::not_found();
    talents.precise_shots                     = find_talent_spell( talent_tree::SPECIALIZATION, "Precise Shots", HUNTER_MARKSMANSHIP );
    talents.precise_shots_buff                = talents.precise_shots.ok() ? find_spell( 260242 ) : spell_data_t::not_found();

    talents.quick_draw                        = find_talent_spell( talent_tree::SPECIALIZATION, "Quick Draw", HUNTER_MARKSMANSHIP );
    talents.avian_specialization              = find_talent_spell( talent_tree::SPECIALIZATION, "Avian Specialization", HUNTER_MARKSMANSHIP );
    talents.unbreakable_bond                  = find_talent_spell( talent_tree::SPECIALIZATION, "Unbreakable Bond", HUNTER_MARKSMANSHIP );
    talents.lock_and_load                     = find_talent_spell( talent_tree::SPECIALIZATION, "Lock and Load", HUNTER_MARKSMANSHIP );
    talents.lock_and_load_buff                = find_spell( 194594 );

    talents.surging_shots                     = find_talent_spell( talent_tree::SPECIALIZATION, "Surging Shots", HUNTER_MARKSMANSHIP );
    talents.tenacious                         = find_talent_spell( talent_tree::SPECIALIZATION, "Tenacious", HUNTER_MARKSMANSHIP );
    talents.cunning                           = find_talent_spell( talent_tree::SPECIALIZATION, "Cunning", HUNTER_MARKSMANSHIP );
    talents.penetrating_shots                 = find_talent_spell( talent_tree::SPECIALIZATION, "Penetrating Shots", HUNTER_MARKSMANSHIP );
    talents.trick_shots                       = find_talent_spell( talent_tree::SPECIALIZATION, "Trick Shots", HUNTER_MARKSMANSHIP );
    talents.trick_shots_data                  = find_spell( 257621 );
    talents.trick_shots_buff                  = find_spell( 257622 );
    talents.aspect_of_the_hydra               = find_talent_spell( talent_tree::SPECIALIZATION, "Aspect of the Hydra", HUNTER_MARKSMANSHIP );

    talents.obsidian_arrowhead                = find_talent_spell( talent_tree::SPECIALIZATION, "Obsidian Arrowhead", HUNTER_MARKSMANSHIP );
    talents.on_target                         = find_talent_spell( talent_tree::SPECIALIZATION, "On Target", HUNTER_MARKSMANSHIP );
    talents.no_scope                          = find_talent_spell( talent_tree::SPECIALIZATION, "No Scope", HUNTER_MARKSMANSHIP );
    talents.explosive_shot                    = find_talent_spell( talent_tree::SPECIALIZATION, "Explosive Shot", HUNTER_MARKSMANSHIP );
    talents.explosive_shot_cleave             = find_spell( 212680 );
    talents.light_ammo                        = find_talent_spell( talent_tree::SPECIALIZATION, "Light Ammo", HUNTER_MARKSMANSHIP );

    talents.kill_shot                         = find_talent_spell( talent_tree::SPECIALIZATION, "Kill Shot", HUNTER_MARKSMANSHIP );
    talents.trueshot                          = find_talent_spell( talent_tree::SPECIALIZATION, "Trueshot", HUNTER_MARKSMANSHIP );
    talents.tactical_reload                   = find_talent_spell( talent_tree::SPECIALIZATION, "Tactical Reload", HUNTER_MARKSMANSHIP );
    talents.unstable_trigger                  = find_talent_spell( talent_tree::SPECIALIZATION, "Unstable Trigger", HUNTER_MARKSMANSHIP );
    talents.unstable_trigger_buff             = talents.unstable_trigger.ok() ? find_spell( 1301778 ) : spell_data_t::not_found();
    talents.precision_detonation              = find_talent_spell( talent_tree::SPECIALIZATION, "Precision Detonation", HUNTER_MARKSMANSHIP );
    talents.critical_precision                = find_talent_spell( talent_tree::SPECIALIZATION, "Critical Precision", HUNTER_MARKSMANSHIP );

    talents.deathblow                         = find_talent_spell( talent_tree::SPECIALIZATION, "Deathblow", HUNTER_MARKSMANSHIP );
    talents.death_bringer_buff                = talents.deathblow.ok() ? find_spell( 1302277 ) : spell_data_t::not_found();
    talents.deadeye                           = find_talent_spell( talent_tree::SPECIALIZATION, "Deadeye", HUNTER_MARKSMANSHIP );
    talents.bullseye                          = find_talent_spell( talent_tree::SPECIALIZATION, "Bullseye", HUNTER_MARKSMANSHIP );
    talents.bullseye_buff                     = talents.bullseye->effectN( 1 ).trigger();
    talents.feathered_frenzy                  = find_talent_spell( talent_tree::SPECIALIZATION, "Feathered Frenzy", HUNTER_MARKSMANSHIP );
    talents.master_marksman                   = find_talent_spell( talent_tree::SPECIALIZATION, "Master Marksman", HUNTER_MARKSMANSHIP );
    talents.master_marksman_bleed             = talents.master_marksman.ok() ? find_spell( 269576 ) : spell_data_t::not_found();
    talents.eagles_accuracy                   = find_talent_spell( talent_tree::SPECIALIZATION, "Eagle's Accuracy", HUNTER_MARKSMANSHIP );

    talents.unmatched_precision               = find_talent_spell( talent_tree::SPECIALIZATION, "Unmatched Precision", HUNTER_MARKSMANSHIP );
    talents.calling_the_shots                 = find_talent_spell( talent_tree::SPECIALIZATION, "Calling the Shots", HUNTER_MARKSMANSHIP );
    talents.unerring_vision                   = find_talent_spell( talent_tree::SPECIALIZATION, "Unerring Vision", HUNTER_MARKSMANSHIP );
    talents.small_game_hunter                 = find_talent_spell( talent_tree::SPECIALIZATION, "Small Game Hunter", HUNTER_MARKSMANSHIP );

    talents.focused_aim                       = find_talent_spell( talent_tree::SPECIALIZATION, "Focused Aim", HUNTER_MARKSMANSHIP );
    talents.bulletstorm                       = find_talent_spell( talent_tree::SPECIALIZATION, "Bulletstorm", HUNTER_MARKSMANSHIP );
    talents.bulletstorm_buff                  = talents.bulletstorm.ok() ? find_spell( 389020 ) : spell_data_t::not_found();
    talents.tensile_bowstring                 = find_talent_spell( talent_tree::SPECIALIZATION, "Tensile Bowstring", HUNTER_MARKSMANSHIP );
    talents.volley                            = find_talent_spell( talent_tree::SPECIALIZATION, "Volley", HUNTER_MARKSMANSHIP );
    talents.volley_data                       = find_spell( 260243 );
    talents.volley_dmg                        = find_spell( 260247 );
    talents.focus_fire                        = find_talent_spell( talent_tree::SPECIALIZATION, "Focus Fire", HUNTER_MARKSMANSHIP );
    talents.focus_fire_buff                   = talents.focus_fire.ok() ? find_spell( 1277549 ) : spell_data_t::not_found();

    talents.windrunner_quiver                 = find_talent_spell( talent_tree::SPECIALIZATION, "Windrunner Quiver", HUNTER_MARKSMANSHIP );
    talents.accuracy_by_volume                = find_talent_spell( talent_tree::SPECIALIZATION, "Accuracy By Volume", HUNTER_MARKSMANSHIP );
    talents.salvo                             = find_talent_spell( talent_tree::SPECIALIZATION, "Salvo", HUNTER_MARKSMANSHIP );
    talents.blood_fletching                   = find_talent_spell( talent_tree::SPECIALIZATION, "Blood Fletching", HUNTER_MARKSMANSHIP );
    talents.blood_fletching_damage            = talents.blood_fletching.ok() ? find_spell( 1319015 ) : spell_data_t::not_found();
    talents.blood_fletching_debuff            = talents.blood_fletching.ok() ? find_spell( 1319016 ) : spell_data_t::not_found();

    talents.take_aim_1                        = find_talent_spell( talent_tree::SPECIALIZATION, "Take Aim", 1 );
    talents.take_aim_2                        = find_talent_spell( talent_tree::SPECIALIZATION, "Take Aim", 2 );
    talents.take_aim_3                        = find_talent_spell( talent_tree::SPECIALIZATION, "Take Aim", 3 );
    talents.spotters_mark_rapid_fire_debuff   = talents.take_aim_3.ok() ? find_spell( 1301098 ) : spell_data_t::not_found();
  }

  // Survival Tree
  if ( specialization() == HUNTER_SURVIVAL )
  {
    specs.aspect_of_the_eagle = find_spell( 186289 );
    specs.harpoon = find_spell( 190925 );
    specs.hatchet_toss = find_spell( 193265 );

    talents.kill_command_sv_player            = find_talent_spell( talent_tree::SPECIALIZATION, "Kill Command", HUNTER_SURVIVAL );
    talents.kill_command_sv_pet               = talents.kill_command_sv_player.ok() ? find_spell( 259277 ) : spell_data_t::not_found();

    talents.wildfire_bomb                     = find_talent_spell( talent_tree::SPECIALIZATION, "Wildfire Bomb", HUNTER_SURVIVAL );
    talents.wildfire_bomb_data                = find_spell( 259495 );
    talents.wildfire_bomb_dmg                 = find_spell( 265157 );
    talents.wildfire_bomb_dot                 = find_spell( 269747 );
    talents.raptor_strike                     = find_talent_spell( talent_tree::SPECIALIZATION, "Raptor Strike", HUNTER_SURVIVAL );
    talents.raptor_strike_eagle               = talents.raptor_strike.ok() ? find_spell( 265189 ) : spell_data_t::not_found();

    talents.raptor_swipe_1                    = find_talent_spell( talent_tree::SPECIALIZATION, "Raptor Swipe", 1 );
    talents.raptor_swipe_2                    = find_talent_spell( talent_tree::SPECIALIZATION, "Raptor Swipe", 2 );
    talents.raptor_swipe_3                    = find_talent_spell( talent_tree::SPECIALIZATION, "Raptor Swipe", 3 );
    talents.raptor_swipe_spell                = talents.raptor_swipe_1.ok() ? find_spell( 1262293 ) : spell_data_t::not_found();
    talents.raptor_swipe_buff                 = talents.raptor_swipe_1.ok() ? find_spell( 1273155 ) : spell_data_t::not_found();

    talents.guerrilla_tactics                 = find_talent_spell( talent_tree::SPECIALIZATION, "Guerrilla Tactics", HUNTER_SURVIVAL );
    talents.tip_of_the_spear                  = find_talent_spell( talent_tree::SPECIALIZATION, "Tip of the Spear", HUNTER_SURVIVAL );
    talents.tip_of_the_spear_buff             = talents.tip_of_the_spear.ok() ? find_spell( 260286 ) : spell_data_t::not_found();
    talents.tip_of_the_spear_boomstick_buff   = talents.tip_of_the_spear.ok() ? find_spell( 471536 ) : spell_data_t::not_found();
    talents.tip_of_the_spear_chakram_buff     = talents.tip_of_the_spear.ok() ? find_spell( 1280140 ) : spell_data_t::not_found();

    talents.lunge                             = find_talent_spell( talent_tree::SPECIALIZATION, "Lunge", HUNTER_SURVIVAL );
    talents.boomstick                         = find_talent_spell( talent_tree::SPECIALIZATION, "Boomstick", HUNTER_SURVIVAL );
    talents.strike_as_one                     = find_talent_spell( talent_tree::SPECIALIZATION, "Strike As One", HUNTER_SURVIVAL );
    talents.strike_as_one_dmg                 = talents.strike_as_one.ok() ? find_spell( 1251779 ) : spell_data_t::not_found();

    talents.shrapnel_bomb                     = find_talent_spell( talent_tree::SPECIALIZATION, "Shrapnel Bomb", HUNTER_SURVIVAL );
    talents.shrapnel_bomb_bleed               = talents.shrapnel_bomb.ok() ? find_spell( 1253171 ) : spell_data_t::not_found();
    talents.shrapnel_bomb_buff                = talents.shrapnel_bomb.ok() ? find_spell( 1292687 ) : spell_data_t::not_found();
    talents.flamebreak                        = find_talent_spell( talent_tree::SPECIALIZATION, "Flamebreak", HUNTER_SURVIVAL );
    talents.bloodseeker                       = find_talent_spell( talent_tree::SPECIALIZATION, "Bloodseeker", HUNTER_SURVIVAL );
    talents.quick_reload                      = find_talent_spell( talent_tree::SPECIALIZATION, "Quick Reload", HUNTER_SURVIVAL );
    talents.flankers_advantage                = find_talent_spell( talent_tree::SPECIALIZATION, "Flanker's Advantage", HUNTER_SURVIVAL );
    talents.sic_em                            = find_talent_spell( talent_tree::SPECIALIZATION, "Sic 'Em", HUNTER_SURVIVAL );
    talents.sic_em_bleed                      = talents.sic_em.ok() ? find_spell( 1253138 ) : spell_data_t::not_found();
    talents.two_against_many                  = find_talent_spell( talent_tree::SPECIALIZATION, "Two Against Many", HUNTER_SURVIVAL );

    talents.mongoose_fury                     = find_talent_spell( talent_tree::SPECIALIZATION, "Mongoose Fury", HUNTER_SURVIVAL );
    talents.mongoose_fury_buff                = find_spell( 259388 ); // Mongoose Fury can be applied without being talented.
    talents.mongoose_rounds                   = find_talent_spell( talent_tree::SPECIALIZATION, "Mongoose Rounds", HUNTER_SURVIVAL );
    talents.wildfire_shells                   = find_talent_spell( talent_tree::SPECIALIZATION, "Wildfire Shells", HUNTER_SURVIVAL );
    talents.shellshock                        = find_talent_spell( talent_tree::SPECIALIZATION, "Shellshock", HUNTER_SURVIVAL );
    talents.primal_surge                      = find_talent_spell( talent_tree::SPECIALIZATION, "Primal Surge", HUNTER_SURVIVAL );

    talents.bloody_claws                      = find_talent_spell( talent_tree::SPECIALIZATION, "Bloody Claws", HUNTER_SURVIVAL );
    talents.wallop                            = find_talent_spell( talent_tree::SPECIALIZATION, "Wallop", HUNTER_SURVIVAL );
    talents.wallop_buff                       = talents.wallop.ok() ? find_spell( 1252741 ) : spell_data_t::not_found();
    talents.improved_wildfire_bomb            = find_talent_spell( talent_tree::SPECIALIZATION, "Improved Wildfire Bomb", HUNTER_SURVIVAL );
    talents.bonding                           = find_talent_spell( talent_tree::SPECIALIZATION, "Bonding", HUNTER_SURVIVAL );
    talents.sweeping_spear                    = find_talent_spell( talent_tree::SPECIALIZATION, "Sweeping Spear", HUNTER_SURVIVAL );
    talents.vulnerability                     = find_talent_spell( talent_tree::SPECIALIZATION, "Vulnerability", HUNTER_SURVIVAL );
    talents.blackrock_munitions               = find_talent_spell( talent_tree::SPECIALIZATION, "Blackrock Munitions", HUNTER_SURVIVAL );
    talents.outland_venom                     = find_talent_spell( talent_tree::SPECIALIZATION, "Outland Venom", HUNTER_SURVIVAL );
    talents.outland_venom_debuff              = talents.outland_venom.ok() ? find_spell( 459941 ) : spell_data_t::not_found();

    talents.explosives_expert                 = find_talent_spell( talent_tree::SPECIALIZATION, "Explosives Expert", HUNTER_SURVIVAL );
    talents.takedown                          = find_talent_spell( talent_tree::SPECIALIZATION, "Takedown", HUNTER_SURVIVAL );
    talents.takedown_energize                 = talents.takedown.ok() ? find_spell( 1258571 ) : spell_data_t::not_found();
    talents.takedown_dmg                      = talents.takedown.ok() ? find_spell( 1253859 ) : spell_data_t::not_found();
    talents.takedown_pet                      = talents.takedown.ok() ? find_spell( 1253862 ) : spell_data_t::not_found();
    talents.killer_companion                  = find_talent_spell( talent_tree::SPECIALIZATION, "Killer Companion", HUNTER_SURVIVAL );

    talents.bombardier                        = find_talent_spell( talent_tree::SPECIALIZATION, "Bombardier", HUNTER_SURVIVAL );
    talents.twin_fangs                        = find_talent_spell( talent_tree::SPECIALIZATION, "Twin Fangs", HUNTER_SURVIVAL );
    talents.savagery_sv                       = find_talent_spell( talent_tree::SPECIALIZATION, "Savagery", HUNTER_SURVIVAL );
    talents.wildfire_infusion                 = find_talent_spell( talent_tree::SPECIALIZATION, "Wildfire Infusion", HUNTER_SURVIVAL );

    talents.grenade_juggler                   = find_talent_spell( talent_tree::SPECIALIZATION, "Grenade Juggler", HUNTER_SURVIVAL );
    talents.grenade_juggler_buff              = talents.grenade_juggler.ok() ? find_spell( 470488 ) : spell_data_t::not_found();
    talents.wildfire_imbuement                = find_talent_spell( talent_tree::SPECIALIZATION, "Wildfire Imbuement", HUNTER_SURVIVAL );
    talents.wildfire_imbuement_dmg            = talents.wildfire_imbuement.ok() ? find_spell( 1252966 ) : spell_data_t::not_found();
    talents.wildfire_imbuement_buff           = talents.wildfire_imbuement.ok() ? find_spell( 1252947 ) : spell_data_t::not_found();
    talents.flanked                           = find_talent_spell( talent_tree::SPECIALIZATION, "Flanked", HUNTER_SURVIVAL );
    talents.lethal_calibration                = find_talent_spell( talent_tree::SPECIALIZATION, "Lethal Calibration", HUNTER_SURVIVAL );
    talents.razor_edge                        = find_talent_spell( talent_tree::SPECIALIZATION, "Razor Edge", HUNTER_SURVIVAL );
  }

  if ( specialization() == HUNTER_MARKSMANSHIP || specialization() == HUNTER_BEAST_MASTERY )
  {
    // Dark Ranger
    talents.black_arrow                 = find_talent_spell( talent_tree::HERO, "Black Arrow" );
    talents.black_arrow_spell           = talents.black_arrow.ok() ? find_spell( 466930 ) : spell_data_t::not_found();
    talents.black_arrow_dot             = talents.black_arrow.ok() ? find_spell( 468572 ) : spell_data_t::not_found();

    talents.bleak_arrows                = find_talent_spell( talent_tree::HERO, "Bleak Arrows" );
    talents.bleak_arrows_spell          = talents.bleak_arrows.ok() ? find_spell( 467718 ) : spell_data_t::not_found();
    talents.soul_drinker                = find_talent_spell( talent_tree::HERO, "Soul Drinker" );
    talents.deathblow_buff              = ( talents.deathblow.ok() || talents.black_arrow.ok() || tier_set.mid_s3_mm_4pc.ok() ) ? find_spell( 378770 ) : spell_data_t::not_found();
    talents.bleak_powder                = find_talent_spell( talent_tree::HERO, "Bleak Powder" );
    talents.bleak_powder_spell          = talents.bleak_powder.ok() ? ( specialization() == HUNTER_MARKSMANSHIP ? find_spell( 467914 ) : find_spell( 472084 ) ) : spell_data_t::not_found();
    talents.corpsecaller                = find_talent_spell( talent_tree::HERO, "Corpsecaller" );
    talents.corpsecaller_minion_summon  = specialization() == HUNTER_MARKSMANSHIP && talents.corpsecaller.ok() ? find_spell( 1264345 ) : spell_data_t::not_found();
    talents.corpsecaller_hound_summon   = specialization() == HUNTER_BEAST_MASTERY && talents.corpsecaller.ok() ? find_spell( 442419 ) : spell_data_t::not_found();

    talents.ebon_bowstring              = find_talent_spell( talent_tree::HERO, "Ebon Bowstring" );
    talents.wailing_dead                = find_talent_spell( talent_tree::HERO, "Wailing Dead" );
    talents.wailing_arrow               = talents.wailing_dead.ok() ? find_spell( 392060 ) : spell_data_t::not_found();
    talents.wailing_arrow_buff          = talents.wailing_dead.ok() ? find_spell( 459808 ) : spell_data_t::not_found();
    talents.wailing_arrow_damage        = talents.wailing_dead.ok() ? find_spell( 392058 ) : spell_data_t::not_found();

    // BracketSim legacy compatibility: Rae'shalare, Death's Whisper (186414). Its equip effect,
    // Banshee's Lament (353511), learns Wailing Arrow 355589 (effect 3), which fires 354831:
    // 277.5% / 112.5% of attack power, 2 s cast, 60 s cooldown, 15 Focus (Wowhead tooltip, 26 Sep
    // 2026, matching the engine's own rows). The spells require level 60, as the bow does. The
    // Dark Ranger's talent version wins when both are present: the game gives one Wailing Arrow.
    if ( !talents.wailing_dead.ok() && find_item_by_id( 186414 ) && find_spell( 355589 )->ok()
         && true_level >= as<int>( find_spell( 355589 )->level() ) )
    {
      legacy_raeshalare             = true;
      talents.wailing_arrow         = find_spell( 355589 );
      talents.wailing_arrow_damage  = find_spell( 354831 );
      // The shipped lists only press Wailing Arrow under hero_tree.dark_ranger, which is dead
      // below 71, so it joins the legacy queue player_t::init_actions() places in the cooldowns.
      if ( legacy_raeshalare_press )
        legacy_apl_actions.emplace_back( "wailing_arrow" );
    }

    talents.blighted_quiver             = find_talent_spell( talent_tree::HERO, "Blighted Quiver" );
    talents.banshees_mark               = find_talent_spell( talent_tree::HERO, "Banshee's Mark" );
    talents.the_bell_tolls              = find_talent_spell( talent_tree::HERO, "The Bell Tolls" );
    talents.umbral_reach                = find_talent_spell( talent_tree::HERO, "Umbral Reach" );
    talents.pact_of_the_hollow          = find_talent_spell( talent_tree::HERO, "Pact of the Hollow" );

    talents.withering_fire              = find_talent_spell( talent_tree::HERO, "Withering Fire" );
    talents.withering_fire_black_arrow  = talents.withering_fire.ok() ? find_spell( 468037 ) : spell_data_t::not_found();
    talents.withering_fire_buff         = talents.withering_fire.ok() ? find_spell( 466991 ) : spell_data_t::not_found();
  }

  if ( specialization() == HUNTER_BEAST_MASTERY || specialization() == HUNTER_SURVIVAL )
  {
    // Pack Leader
    talents.howl_of_the_pack_leader                       = find_talent_spell( talent_tree::HERO, "Howl of the Pack Leader" );
    talents.howl_of_the_pack_leader_wyvern_ready_buff     = talents.howl_of_the_pack_leader.ok() ? find_spell( 471878 ) : spell_data_t::not_found();
    talents.howl_of_the_pack_leader_boar_ready_buff       = talents.howl_of_the_pack_leader.ok() ? find_spell( 472324 ) : spell_data_t::not_found();
    talents.howl_of_the_pack_leader_bear_ready_buff       = talents.howl_of_the_pack_leader.ok() ? find_spell( 472325 ) : spell_data_t::not_found();
    talents.howl_of_the_pack_leader_cooldown_buff         = talents.howl_of_the_pack_leader.ok() ? find_spell( 471877 ) : spell_data_t::not_found();
    talents.howl_of_the_pack_leader_wyvern_summon         = talents.howl_of_the_pack_leader.ok() ? find_spell( 1222271 ) : spell_data_t::not_found();
    talents.howl_of_the_pack_leader_wyvern_buff           = talents.howl_of_the_pack_leader.ok() ? find_spell( 471881 ) : spell_data_t::not_found();
    talents.howl_of_the_pack_leader_boar_charge_trigger   = talents.howl_of_the_pack_leader.ok() ? find_spell( 472020 ) : spell_data_t::not_found();
    talents.howl_of_the_pack_leader_boar_charge_impact    = talents.howl_of_the_pack_leader.ok() ? find_spell( 471936 ) : spell_data_t::not_found();
    talents.howl_of_the_pack_leader_boar_charge_cleave    = talents.howl_of_the_pack_leader.ok() ? find_spell( 471938 ) : spell_data_t::not_found();
    talents.howl_of_the_pack_leader_bear_summon           = talents.howl_of_the_pack_leader.ok() ? find_spell( 471993 ) : spell_data_t::not_found();
    talents.howl_of_the_pack_leader_bear_buff             = talents.howl_of_the_pack_leader.ok() ? find_spell( 1225858 ) : spell_data_t::not_found();
    talents.howl_of_the_pack_leader_bear_bleed            = talents.howl_of_the_pack_leader.ok() ? find_spell( 471999 ) : spell_data_t::not_found();

    talents.pack_mentality                                = find_talent_spell( talent_tree::HERO, "Pack Mentality" );
    talents.dire_summons                                  = find_talent_spell( talent_tree::HERO, "Dire Summons" );
    talents.better_together                               = find_talent_spell( talent_tree::HERO, "Better Together" );

    talents.ursine_fury                                   = find_talent_spell( talent_tree::HERO, "Ursine Fury" );
    talents.dire_beast_summon                             = find_spell( 219199 );
    talents.sharpened_claws                               = find_talent_spell( talent_tree::HERO, "Sharpened Claws" );
    talents.fury_of_the_wyvern                            = find_talent_spell( talent_tree::HERO, "Fury of the Wyvern" );
    talents.hogstrider                                    = find_talent_spell( talent_tree::HERO, "Hogstrider" );
    talents.hogstrider_buff                               = talents.hogstrider.ok() ? find_spell( 472640 ) : spell_data_t::not_found();
    talents.lethal_barbs                                  = find_talent_spell( talent_tree::HERO, "Lethal Barbs" );
    talents.lethal_barbs_energize                         = talents.lethal_barbs.ok() ? find_spell( 1264783 ) : spell_data_t::not_found();
    proc_data_entries.lethal_barbs_energize               = talents.lethal_barbs.ok() ? find_spell( 1264783 ) : spell_data_t::not_found();

    talents.no_mercy                                      = find_talent_spell( talent_tree::HERO, "No Mercy" );
    talents.hoof_and_blade                                = find_talent_spell( talent_tree::HERO, "Hoof and Blade" );
    talents.wyverns_gaze                                  = find_talent_spell( talent_tree::HERO, "Wyvern's Gaze" );
    talents.sharpened_fangs                               = find_talent_spell( talent_tree::HERO, "Sharpened Fangs" );

    talents.stampede                                      = find_talent_spell( talent_tree::HERO, "Stampede!" );
    talents.stampede_incoming_buff                        = talents.stampede.ok() ? find_spell( 1258338 ) : spell_data_t::not_found();
    talents.stampede_trigger                              = talents.stampede.ok() ? find_spell( 1258344 ) : spell_data_t::not_found();
    talents.stampede_dmg                                  = talents.stampede.ok() ? find_spell( 201594 ) : spell_data_t::not_found();
  }

  if ( specialization() == HUNTER_MARKSMANSHIP || specialization() == HUNTER_SURVIVAL )
  {
    // Sentinel
    talents.sentinel                 = find_talent_spell( talent_tree::HERO, "Sentinel" );
    talents.sentinels_mark           = talents.sentinel.ok() ? find_spell( 1253601 ) : spell_data_t::not_found();

    talents.dont_look_back           = find_talent_spell( talent_tree::HERO, "Don't Look Back" );
    talents.moons_blessing           = find_talent_spell( talent_tree::HERO, "Moon's Blessing" );
    talents.sanctified_armaments     = find_talent_spell( talent_tree::HERO, "Sanctified Armaments" );
    talents.sanctified_armaments_dot = talents.sanctified_armaments.ok() ? find_spell( 1253836 ) : spell_data_t::not_found();
    talents.moonlight_chakram        = find_talent_spell( talent_tree::HERO, "Moonlight Chakram" );
    talents.moonlight_chakram_spell  = talents.moonlight_chakram.ok() ? find_spell( 1264949 ) : spell_data_t::not_found();
    talents.moonlight_chakram_damage = talents.moonlight_chakram.ok() ? find_spell( 1266081 ) : spell_data_t::not_found();
    talents.moonlight_chakram_buff   = talents.moonlight_chakram.ok() ? find_spell( 1264946 ) : spell_data_t::not_found();

    talents.stargazer                = find_talent_spell( talent_tree::HERO, "Stargazer" );
    talents.stargazer_buff           = talents.stargazer.ok() ? find_spell( 1253750 ) : spell_data_t::not_found();
    talents.open_fire                = find_talent_spell( talent_tree::HERO, "Open Fire" );
    talents.cant_miss_wont_miss      = find_talent_spell( talent_tree::HERO, "Can't Miss, Won't Miss" );
    talents.invigorating_pulse       = find_talent_spell( talent_tree::HERO, "Invigorating Pulse" );
    talents.twilight_requiem         = find_talent_spell( talent_tree::HERO, "Twilight Requiem" );
    talents.twilight_requiem_damage  = talents.twilight_requiem.ok() ? find_spell( 1266096 ) : spell_data_t::not_found();
    talents.stalk_and_strike         = find_talent_spell( talent_tree::HERO, "Stalk and Strike" );

    talents.arcane_talons            = find_talent_spell( talent_tree::HERO, "Arcane Talons" );
    talents.lunar_calling            = find_talent_spell( talent_tree::HERO, "Lunar Calling" );
    talents.radiant_edge             = find_talent_spell( talent_tree::HERO, "Radiant Edge" );
    
    talents.lunar_storm              = find_talent_spell( talent_tree::HERO, "Lunar Storm" );
    talents.lunar_storm_dmg          = talents.lunar_storm.ok() ? find_spell( 1253733 ) : spell_data_t::not_found();
  }

  // Mastery
  mastery.master_of_beasts     = find_mastery_spell( HUNTER_BEAST_MASTERY );
  mastery.sniper_training      = find_mastery_spell( HUNTER_MARKSMANSHIP );
  mastery.spirit_bond          = find_mastery_spell( HUNTER_SURVIVAL );
  mastery.spirit_bond_buff     = mastery.spirit_bond.ok() ? find_spell( 459722 ) : spell_data_t::not_found();

  // Spec spells
  specs.pet_damage           = find_spell( 1284992 );
  specs.hunter               = find_spell( 137014 );
  specs.beast_mastery_hunter = find_specialization_spell( "Beast Mastery Hunter" );
  specs.marksmanship_hunter  = find_specialization_spell( "Marksmanship Hunter" );
  specs.survival_hunter      = find_specialization_spell( "Survival Hunter" );

  specs.auto_shot            = find_spell( 75 );
  specs.freezing_trap        = find_class_spell( "Freezing Trap" );
  specs.arcane_shot          = talents.cobra_shot.ok() ? spell_data_t::not_found() : find_class_spell( "Arcane Shot" );
  specs.steady_shot          = talents.pack_tactics.ok() ?  spell_data_t::not_found() : find_class_spell( "Steady Shot" );
  specs.steady_shot_energize = find_spell( 77443 );
  specs.flare                = find_class_spell( "Flare" );
  specs.call_pet             = find_spell( 883 );

  // Tier Sets
  tier_set.mid_s1_bm_2pc        = sets->set( HUNTER_BEAST_MASTERY, MID1, B2 );
  tier_set.mid_s1_bm_4pc        = sets->set( HUNTER_BEAST_MASTERY, MID1, B4 );

  tier_set.mid_s1_mm_2pc        = sets->set( HUNTER_MARKSMANSHIP, MID1, B2 );
  tier_set.mid_s1_mm_4pc        = sets->set( HUNTER_MARKSMANSHIP, MID1, B4 );
  tier_set.mid_s1_mm_4pc_damage = tier_set.mid_s1_mm_4pc.ok() ? find_spell( 1271682 ) : spell_data_t::not_found();

  tier_set.mid_s1_sv_2pc        = sets->set( HUNTER_SURVIVAL, MID1, B2 );
  tier_set.mid_s1_sv_4pc        = sets->set( HUNTER_SURVIVAL, MID1, B4 );

  tier_set.mid_s2_bm_2pc        = sets->set( HUNTER_BEAST_MASTERY, MID2, B2 );
  tier_set.mid_s2_bm_4pc        = sets->set( HUNTER_BEAST_MASTERY, MID2, B4 );
  tier_set.mid_s2_bm_4pc_buff   = tier_set.mid_s2_bm_4pc.ok() ? find_spell( 1299389 ) : spell_data_t::not_found();
  tier_set.mid_s2_bm_4pc_damage = tier_set.mid_s2_bm_4pc.ok() ? find_spell( 1299409 ) : spell_data_t::not_found();

  tier_set.mid_s2_mm_2pc        = sets->set( HUNTER_MARKSMANSHIP, MID2, B2 );
  tier_set.mid_s2_mm_4pc        = sets->set( HUNTER_MARKSMANSHIP, MID2, B4 );

  tier_set.mid_s2_sv_2pc        = sets->set( HUNTER_SURVIVAL, MID2, B2 );
  tier_set.mid_s2_sv_4pc        = sets->set( HUNTER_SURVIVAL, MID2, B4 );

  tier_set.mid_s3_bm_2pc        = sets->set( HUNTER_BEAST_MASTERY, MID3, B2 );
  tier_set.mid_s3_bm_4pc        = sets->set( HUNTER_BEAST_MASTERY, MID3, B4 );
  tier_set.mid_s3_bm_void_claws = tier_set.mid_s3_bm_2pc.ok() ? find_spell( 1326577 ) : spell_data_t::not_found();
  tier_set.mid_s3_bm_void_nova  = tier_set.mid_s3_bm_2pc.ok() ? find_spell( 1326578 ) : spell_data_t::not_found();

  tier_set.mid_s3_mm_2pc           = sets->set( HUNTER_MARKSMANSHIP, MID3, B2 );
  tier_set.mid_s3_mm_4pc           = sets->set( HUNTER_MARKSMANSHIP, MID3, B4 );
  tier_set.mid_s3_mm_void_shot     = tier_set.mid_s3_mm_2pc.ok() ? find_spell( 1326251 ) : spell_data_t::not_found();
  tier_set.mid_s3_mm_shadow_hunter = tier_set.mid_s3_mm_2pc.ok() ? find_spell( 1327270 ) : spell_data_t::not_found();

  tier_set.mid_s3_sv_2pc           = sets->set( HUNTER_SURVIVAL, MID3, B2 );
  tier_set.mid_s3_sv_4pc           = sets->set( HUNTER_SURVIVAL, MID3, B4 );
  tier_set.mid_s3_sv_twilight_rot  = tier_set.mid_s3_sv_2pc.ok() ? find_spell( 1327054 ) : spell_data_t::not_found();
  tier_set.mid_s3_sv_twilight_nova = tier_set.mid_s3_sv_4pc.ok() ? find_spell( 1327047 ) : spell_data_t::not_found();

  // Cooldowns
  cooldowns.salvo->duration = talents.volley->duration();

  cooldowns.dire_beast->duration = talents.dire_beast->internal_cooldown();

  cooldowns.strike_as_one->duration = talents.strike_as_one->internal_cooldown();

  cooldowns.bleak_powder->duration = talents.bleak_powder->internal_cooldown();

  // Register passives
  register_passive_effect_mask( talents.precision_strikes, 
                                specialization() == HUNTER_BEAST_MASTERY ||
                                specialization() == HUNTER_MARKSMANSHIP
                                                    ? effect_mask_t( true ).disable( 2 )
                                                    : effect_mask_t( true ).disable( 1 ) );

  register_passive_effect_mask( talents.lethal_barbs, 
                                specialization() == HUNTER_BEAST_MASTERY ||
                                specialization() == HUNTER_MARKSMANSHIP
                                                    ? effect_mask_t( true ).disable( 3 )
                                                    : effect_mask_t( true ).disable( 2 ) );

  register_passive_effect_mask( talents.better_together, 
                                specialization() == HUNTER_BEAST_MASTERY
                                                    ? effect_mask_t( true ).disable( 2, 3 )
                                                    : effect_mask_t( true ).disable( 1, 4 ) );

  register_passive_effect_mask( talents.no_mercy, 
                                specialization() == HUNTER_BEAST_MASTERY 
                                                    ? effect_mask_t( true ).disable( 2 )
                                                    : effect_mask_t( true ).disable( 1 ) );

  register_passive_effect_mask( talents.the_bell_tolls,
                                specialization() == HUNTER_BEAST_MASTERY
                                                    ? effect_mask_t( true ).disable( 1, 3 )
                                                    : effect_mask_t( true ).disable( 2, 4 ) );

  register_passive_effect_mask( talents.hoof_and_blade, effect_mask_t( true ).disable( 3 ) );

  deregister_passive_spell( talents.penetrating_shots );

  parse_all_class_passives();
  parse_all_passive_talents();
  parse_all_passive_sets();
  parse_raid_buffs();
}

void hunter_t::init_base_stats()
{
  if ( base.distance < 1 )
  {
    base.distance = 40;
    if ( specialization() == HUNTER_SURVIVAL )
      base.distance = 5;
  }

  base.attack_power_per_strength = 0;
  base.attack_power_per_agility  = 1;
  base.spell_power_per_intellect = 1;

  player_t::init_base_stats();

  // Audit 4 (11 Nov 2026): Primeval Intuition - "Your maximum Focus is increased to 120" (288571 effect 2, +20;
  // BfA hunter_t::init_base_stats). Only its Critical Strike stacks were ported.
  if ( legacy_azerite.primeval_intuition.ok() )
    resources.base[ RESOURCE_FOCUS ] += find_spell( 288571 )->effectN( 2 ).base_value();

  if ( talents.touch_of_grass.ok() )
  {
    resources.initial_multiplier[ RESOURCE_HEALTH ] *= 1.0 + talents.touch_of_grass->effectN( 1 ).percent();
  }
}

void hunter_t::create_actions()
{
  player_t::create_actions();

  if ( shadowlands_legacy.serpentstalkers_trickery )
    actions.legacy_serpent_sting = new attacks::legacy_serpent_sting_t( this );

  if ( talents.laceration.ok() )
    actions.laceration = new attacks::laceration_t( this );
  
  if ( talents.howl_of_the_pack_leader.ok() )
    actions.boar_charge = new attacks::boar_charge_t( this );

  if ( talents.lunar_storm.ok() )
    actions.lunar_storm = new attacks::lunar_storm_t( this );

  if ( talents.snakeskin_quiver.ok() )
    actions.snakeskin_quiver = new attacks::cobra_shot_snakeskin_quiver_t( this );

  if ( talents.stampede.ok() )
    actions.stampede = new attacks::stampede_t( this );

  if ( tier_set.mid_s1_mm_4pc.ok() )
    actions.let_fly = new attacks::let_fly_t( this );

  if ( tier_set.mid_s2_bm_4pc.ok() )
    actions.cobra_cleave = new attacks::cobra_cleave_t( this );

  if ( tier_set.mid_s3_mm_2pc.ok() )
    actions.void_shot = new attacks::void_shot_t( this );

  if ( tier_set.mid_s3_sv_2pc.ok() )
    actions.twilight_rot = new attacks::twilight_rot_t( this );

  if ( tier_set.mid_s3_sv_4pc.ok() )
    actions.twilight_nova = new attacks::twilight_nova_t( this );
}

struct legacy_trick_shots_buff_t : public buff_t
{
  using buff_t::buff_t;

  void execute( int stacks, double value, timespan_t duration ) override
  {
    buff_t::execute( stacks, value, duration );
    debug_cast<hunter_t*>( player )->trigger_legacy_unblinking_vigil();
  }
};

void hunter_t::create_buffs()
{
  player_t::create_buffs();

  if ( auto talisman = find_item_by_id( 32487 ) )
  {
    auto b = make_buff<stat_buff_t>( this, "deadly_aim", find_spell( 40487 ), talisman );
    b->stats.clear();
    b->add_stat( STAT_ATTACK_POWER, find_spell( 40487 )->effectN( 1 ).average( talisman ) );
    bracketsim_deadly_aim = b;
  }

  // BracketSim legacy compatibility: Shadowlands runeforge legendaries.
  buffs.legacy_eagletalons_true_focus =
      make_buff( this, "legacy_eagletalons_true_focus", find_spell( 336851 ) )
          ->set_default_value_from_effect( 1 )
          ->set_chance( shadowlands_legacy.eagletalons_true_focus ? 1.0 : 0.0 );
  buffs.legacy_strength_of_the_pack = make_buff( this, "legacy_strength_of_the_pack", find_spell( 341223 ) )
                                          ->set_duration( find_spell( 341223 )->duration() > 0_ms ? find_spell( 341223 )->duration() : 4_s )
                                          ->set_default_value( legacy_conduits.percent( 224 ) )
                                          ->add_invalidate( CACHE_PLAYER_DAMAGE_MULTIPLIER )
                                          ->set_chance( legacy_conduits.has( 224 ) ? 1.0 : 0.0 );
  buffs.legacy_pact_of_the_soulstalkers =
      make_buff( this, "legacy_pact_of_the_soulstalkers", find_spell( 356263 ) )
          ->set_default_value_from_effect( 1 )
          ->set_pct_buff_type( STAT_PCT_BUFF_CRIT )
          ->set_chance( shadowlands_legacy.pact_of_the_soulstalkers ? 1.0 : 0.0 );
  // Flayer's Mark comes off Flayed Shot and is what Pouch of Razor Fragments
  // reads, so it only exists when the covenant is on.
  //
  // The chance is Flayed Shot's own effect 2 - a 15 Dummy its description
  // names: "you have a $s2% chance to gain Flayer's Mark". An earlier pass set
  // this to 1.0 on the belief that the buff carried its own chance; it does
  // not, and the result was a Flayer's Mark on every tick of the dot.
  //
  // BracketSim legacy compatibility: Empowered Release (conduit 139) adds its
  // effect 1 to that chance. That half is a flat five points and does NOT
  // rank-scale; only the Kill Shot damage below does.
  buffs.legacy_flayers_mark =
      make_buff( this, "legacy_flayers_mark", find_spell( 324156 ) )
          ->set_chance( legacy_covenant.flayed_shot->ok()
                            ? legacy_covenant.flayed_shot->effectN( 2 ).percent() +
                                  ( legacy_conduits.has( 139 )
                                        ? find_spell( 339059 )->effectN( 1 ).percent()
                                        : 0.0 )
                            : 0.0 );

  // BracketSim legacy compatibility: Empowered Release (conduit 139) rides
  // along with Flayer's Mark and raises the Kill Shot it frees.
  buffs.legacy_empowered_release =
      make_buff( this, "legacy_empowered_release", find_spell( 339061 ) )
          ->set_default_value( legacy_conduits.percent( 139 ) )
          ->set_chance( legacy_conduits.has( 139 ) ? 1.0 : 0.0 );

  // BracketSim legacy compatibility: Flame Infusion (conduit 252). Buff spell
  // 341401 is absent from Midnight, so its 8 second duration and 2 stack cap
  // come from the archived 9.2.7 client data - the same source
  // legacy_conduits.hpp already carries its rank table from. Without the stack
  // cap it would ramp without limit for the whole fight.
  buffs.legacy_flame_infusion =
      make_buff( this, "legacy_flame_infusion", find_spell( 341401 ) )
          ->set_duration( timespan_t::from_seconds( 8.0 ) )
          ->set_max_stack( 2 )
          ->set_default_value( legacy_conduits.percent( 252 ) )
          ->set_chance( legacy_conduits.has( 252 ) ? 1.0 : 0.0 );
  buffs.legacy_flamewakers_cobra_sting =
      make_buff( this, "legacy_flamewakers_cobra_sting", find_spell( 336826 ) )
          ->set_chance( shadowlands_legacy.flamewakers_cobra_sting ? 1.0 : 0.0 );
  buffs.legacy_nesingwarys_apparatus =
      make_buff( this, "legacy_nesingwarys_apparatus", find_spell( 336744 ) )
          ->set_default_value_from_effect( 2 )
          ->set_chance( shadowlands_legacy.nesingwarys_apparatus ? 1.0 : 0.0 );
  buffs.legacy_resonating_arrow =
    make_buff( this, "resonating_arrow", find_spell( 308498 ) )
      ->set_default_value( find_spell( 308498 )->effectN( 1 ).percent() );

  // Spirit Attunement (conduit 140): "Wild Spirits lasts 3 sec longer".
  buffs.legacy_wild_spirits =
    make_buff( this, "wild_spirits", find_spell( 328837 ) )
      ->set_duration( find_spell( 328837 )->duration() + ( legacy_conduits.has( 140 ) ? 3_s : 0_s ) )
      ->set_default_value( find_spell( 328275 )->effectN( 2 ).percent() );

  buffs.legacy_secrets_of_the_unblinking_vigil =
      make_buff( this, "legacy_secrets_of_the_unblinking_vigil", find_spell( 336892 ) )
          ->set_chance( shadowlands_legacy.secrets_of_the_unblinking_vigil ? 1.0 : 0.0 );

  // BracketSim legacy compatibility: Battle for Azeroth Azerite trait buffs.
  buffs.blur_of_talons = make_buff<stat_buff_t>( this, "blur_of_talons", find_spell( 277969 ) )
    ->add_stat( STAT_AGILITY, legacy_azerite.blur_of_talons.value( 1 ) )
    ->set_trigger_spell( legacy_azerite.blur_of_talons );
  buffs.dance_of_death = make_buff<stat_buff_t>( this, "dance_of_death", find_spell( 274443 ) )
    ->add_stat( STAT_AGILITY, legacy_azerite.dance_of_death.value( 1 ) );
  buffs.haze_of_rage = make_buff<stat_buff_t>( this, "haze_of_rage", find_spell( 273264 ) )
    ->add_stat( STAT_AGILITY, legacy_azerite.haze_of_rage.value( 1 ) )
    ->set_trigger_spell( legacy_azerite.haze_of_rage );
  buffs.in_the_rhythm = make_buff<stat_buff_t>( this, "in_the_rhythm", find_spell( 272733 ) )
    ->add_stat( STAT_HASTE_RATING, legacy_azerite.in_the_rhythm.value( 1 ) )
    ->set_trigger_spell( legacy_azerite.in_the_rhythm );
  // BracketSim legacy compatibility: spell 193530 was removed from the
  // current DBC. The 2026-09-07 a test character combat log proves that a Vision
  // of Perfection proc still applies Aspect of the Wild for ~35% of its old
  // 20-second duration. The historical aura granted 10% crit and 5 Focus per
  // second to both Hunter and main pet; action-level code above handles crit
  // and the retired 200 ms GCD reduction with the original family flag.
  // BracketSim legacy compatibility: Brutal Projectiles. Spells 339924, 339928
  // and 339929 are all absent from Midnight, so the chance, the durations and
  // the 20 stack cap are read from the archived 9.2.7 client data that
  // legacy_conduits.hpp already carries its rank table from. The 6% per stack
  // is rank scaled and still comes from the rank table.
  buffs.legacy_brutal_projectiles =
    make_buff( this, "legacy_brutal_projectiles" )
      ->set_duration( 25_s )
      ->set_max_stack( 1 )
      ->set_chance( legacy_conduits.has( 189 ) ? 10.0 / 100.0 : 0.0 );

  buffs.legacy_brutal_projectiles_hidden =
    make_buff( this, "legacy_brutal_projectiles_hidden" )
      ->set_duration( timespan_t::zero() )
      ->set_max_stack( 20 )
      ->set_default_value( legacy_conduits.percent( 189 ) )
      ->set_chance( legacy_conduits.has( 189 ) ? 1.0 : 0.0 );

  buffs.legacy_aspect_of_the_wild =
    make_buff( this, "aspect_of_the_wild" )
      ->set_duration( 20_s )
      ->set_period( 1_s )
      ->set_default_value( 0.10 )
      ->set_tick_callback( [ this ]( buff_t*, int, timespan_t ) {
        resource_gain( RESOURCE_FOCUS, 5.0, gains.legacy_aspect_of_the_wild );
        if ( auto pet = pets.main )
          pet->resource_gain( RESOURCE_FOCUS, 5.0, gains.legacy_aspect_of_the_wild );
      } );
  // BracketSim legacy (12 Nov 2026): Coordinated Assault (360952) - "You and your pet attack as one, increasing all
  // damage you both deal by 20%" - is not a Survival ability here (Takedown replaced it); Vision of Perfection procs it.
  buffs.legacy_coordinated_assault =
    make_buff( this, "coordinated_assault", find_spell( 360952 ) )
      ->set_default_value( find_spell( 360952 )->effectN( 2 ).percent() )
      ->set_cooldown( 0_ms )
      ->add_invalidate( CACHE_PLAYER_DAMAGE_MULTIPLIER )
      ->set_stack_change_callback( [ this ]( buff_t*, int, int ) {
        for ( auto pet : pet_list )
          pet->invalidate_cache( CACHE_PLAYER_DAMAGE_MULTIPLIER );
      } )
      ->set_chance( specialization() == HUNTER_SURVIVAL && find_azerite_essence( "Vision of Perfection" ).is_major() );
  buffs.primal_instincts = make_buff<stat_buff_t>( this, "primal_instincts", find_spell( 279810 ) )
    ->add_stat( STAT_MASTERY_RATING, legacy_azerite.primal_instincts.value( 1 ) )
    ->set_trigger_spell( legacy_azerite.primal_instincts );
  buffs.primeval_intuition = make_buff<stat_buff_t>( this, "primeval_intuition", find_spell( 288573 ) )
    ->add_stat( STAT_CRIT_RATING, legacy_azerite.primeval_intuition.value( 1 ) )
    ->set_trigger_spell( legacy_azerite.primeval_intuition );

  // Hunter Tree

  buffs.deathblow = make_buff( this, "deathblow", talents.deathblow_buff );
  // By default, subject Deathblow to aura delay which allows queued casts to consume an existing Deathblow before a new Deathblow is applied.
  buffs.deathblow->activated = false;
  // By deafult, subject Deathblow to stack reaction, which allows may_react() in the ready().
  buffs.deathblow->reactable = true;

  // Marksmanship Tree

  buffs.death_bringer =
    make_buff( this, "death_bringer", talents.death_bringer_buff )
      ->set_chance( talents.deathblow.ok() );

  // BracketSim legacy (4 Oct 2026): Powerful Precision (conduit 199) adds to Precise Shots' damage bonus.
  buffs.precise_shots = 
    make_buff( this, "precise_shots", talents.precise_shots_buff )
      ->set_default_value( talents.precise_shots_buff->effectN( 1 ).percent() + legacy_conduits.percent( 199 ) );

  // BracketSim legacy compatibility: Secrets of the Unblinking Vigil rolls on every Trick Shots trigger, refreshes
  // included - 25 Nov 2026 audit #34 (9.2.7 sc_hunter.cpp:2337-2352 trick_shots_t::execute); a stack-change callback
  // missed every refresh.
  buffs.trick_shots =
    make_buff<legacy_trick_shots_buff_t>( this, "trick_shots", talents.trick_shots_buff );
  
  buffs.lock_and_load =
    make_buff( this, "lock_and_load", talents.lock_and_load_buff )
      ->set_stack_change_callback(
        [ this ]( buff_t*, int _old, int _new ) {
          if ( _new > _old )
            cooldowns.aimed_shot->reset( true );
        } );

  buffs.shadow_hunter =
    make_buff( this, "shadow_hunter", tier_set.mid_s3_mm_shadow_hunter )
      ->set_stack_change_callback( [ this ]( buff_t*, int, int ) {
        cooldowns.aimed_shot->adjust_recharge_multiplier();
        cooldowns.rapid_fire->adjust_recharge_multiplier();
      } );

  // BracketSim legacy (4 Oct 2026): Sharpshooter's Focus (conduit 188) - "Trueshot lasts X% longer".
  buffs.trueshot =
    make_buff( this, "trueshot", talents.trueshot )
      ->set_duration( talents.trueshot->duration() * ( 1.0 + legacy_conduits.percent( 188 ) ) )
      ->set_cooldown( 0_s )
      ->set_refresh_behavior( buff_refresh_behavior::EXTEND )
      ->add_invalidate( cache_e::CACHE_CRIT_CHANCE )
      ->set_stack_change_callback(
        [ this ]( buff_t*, int, int new_ ) {
          cooldowns.aimed_shot->adjust_recharge_multiplier();
          cooldowns.rapid_fire->adjust_recharge_multiplier();

          // Legacy Azerite: Unerring Vision runs for as long as Trueshot does.
          if ( legacy_azerite.unerring_vision.ok() )
          {
            if ( new_ > 0 )
              buffs.legacy_unerring_vision_driver->trigger( 1, buff_t::DEFAULT_VALUE(), 1.0,
                                                            buffs.trueshot->remains() );
            else
              buffs.legacy_unerring_vision_driver->expire();
          }
        } );

  // Legacy Azerite: Unerring Vision stacks a crit buff for as long as Trueshot
  // is up.
  buffs.legacy_unerring_vision =
    make_buff<stat_buff_t>( this, "legacy_unerring_vision", find_spell( 274447 ) )
      ->add_stat( STAT_CRIT_RATING, legacy_azerite.unerring_vision.value( 1 ) );
  buffs.legacy_unerring_vision_driver =
    make_buff( this, "legacy_unerring_vision_driver", find_spell( 274446 ) )
      ->set_quiet( true )
      ->set_tick_zero( true )
      ->set_tick_callback( [ this ]( buff_t*, int, timespan_t ) { buffs.legacy_unerring_vision->trigger(); } )
      ->set_chance( legacy_azerite.unerring_vision.ok() ? 1.0 : 0.0 );

  buffs.unstable_trigger =
    make_buff( this, "unstable_trigger", talents.unstable_trigger_buff )
      ->set_chance( talents.unstable_trigger.ok() );

  buffs.bullseye =
    make_buff( this, "bullseye", talents.bullseye_buff )
      ->set_default_value_from_effect( 1 )
      ->set_chance( talents.bullseye.ok() );

  buffs.bulletstorm =
    make_buff( this, "bulletstorm", talents.bulletstorm_buff )
      ->set_default_value_from_effect( 1 )
      ->set_chance( talents.bulletstorm.ok() );

  buffs.volley =
    make_buff( this, "volley", talents.volley_data )
      -> set_cooldown( 0_ms )
      -> disable_ticking( true ) // disable ticks as an optimization
      -> set_refresh_behavior( buff_refresh_behavior::DURATION );

  buffs.focus_fire = 
    make_buff( this, "focus_fire", talents.focus_fire_buff )
      -> set_default_value_from_effect( 1 );

  // Beast Mastery Tree

  buffs.barbed_shot = 
    make_buff( this, "barbed_shot", talents.barbed_shot_buff )
      ->set_default_value( talents.barbed_shot_buff->effectN( 1 ).resource( RESOURCE_FOCUS ) )
      ->set_stack_behavior( buff_stack_behavior::ASYNCHRONOUS )
      ->set_freeze_stacks( true )
      ->set_tick_callback( [ this ]( buff_t* b, int, timespan_t ) {
            resource_gain( RESOURCE_FOCUS, b->check_stack_value(), gains.barbed_shot, actions.barbed_shot );
          } );

  // BracketSim legacy compatibility: One With the Beast also raises the
  // hunter's own Bestial Wrath. Shadowlands did this with
  // apply_affecting_conduit; the conduit spell is not in Midnight's data, so
  // the rank value is added to the buff's own percent instead.
  buffs.bestial_wrath =
    make_buff( this, "bestial_wrath", talents.bestial_wrath )
      -> set_cooldown( 0_ms )
      -> set_default_value( talents.bestial_wrath -> effectN( 1 ).percent() +
                            legacy_conduits.percent( 185 ) );

  buffs.beast_cleave = 
    make_buff( this, "beast_cleave", find_spell( 268877 ) )
    -> set_duration( talents.beast_cleave -> effectN( 2 ).time_value() );

  buffs.huntmasters_call = 
    make_buff( this, "huntmasters_call", find_spell( 459731 ) );

  buffs.summon_fenryr = 
    make_buff( this, "summon_fenryr", find_spell ( 459735 ) )
    -> set_default_value_from_effect( 2 )
    -> set_pct_buff_type( STAT_PCT_BUFF_HASTE );

  buffs.summon_hati = 
    make_buff( this, "summon_hati", find_spell( 459738 ) )
      -> add_invalidate( CACHE_PET_DAMAGE_MULTIPLIER )
      -> set_default_value_from_effect( 2 );

  buffs.natures_ally_3 = 
    make_buff( this, "natures_ally", talents.natures_ally_3_buff )
      -> set_default_value( talents.natures_ally_3_buff->effectN( 1 ).percent() );

  buffs.bloody_frenzy = 
    make_buff( this, "bloody_frenzy", talents.bloody_frenzy_buff )
      -> set_default_value_from_effect( 1 );

  // Survival Tree

  buffs.tip_of_the_spear =
    make_buff( this, "tip_of_the_spear", talents.tip_of_the_spear_buff )
      ->set_default_value_from_effect( 1 )
      ->set_chance( talents.tip_of_the_spear.ok() );

  buffs.tip_of_the_spear_boomstick =
    make_buff( this, "tip_of_the_spear_boomstick", talents.tip_of_the_spear_boomstick_buff )
      ->set_default_value_from_effect( 1 )
      ->set_chance( talents.tip_of_the_spear.ok() );

  buffs.tip_of_the_spear_chakram = 
    make_buff( this, "tip_of_the_spear_chakram", talents.tip_of_the_spear_chakram_buff )
      ->set_default_value_from_effect( 1 )
      ->set_chance( talents.tip_of_the_spear.ok() );
  
  buffs.mongoose_fury =
    make_buff( this, "mongoose_fury", talents.mongoose_fury_buff )
      ->set_default_value_from_effect( 1 )
      ->set_stack_change_callback( [ this ]( buff_t*, int old, int cur ) {
        if ( cur > old && rng().roll( talents.wallop->effectN( 1 ).percent() ) )
          buffs.wallop->trigger();
      } );

  buffs.bloodseeker =
    make_buff( this, "bloodseeker", find_spell( 260249 ) )
      -> set_default_value_from_effect( 1 )
      -> add_invalidate( CACHE_AUTO_ATTACK_SPEED );

  buffs.aspect_of_the_eagle =
    make_buff( this, "aspect_of_the_eagle", specs.aspect_of_the_eagle )
      -> set_cooldown( 0_ms );

  buffs.takedown = 
    make_buff( this, "takedown", talents.takedown )
      ->set_default_value_from_effect( 1 )
      ->set_cooldown( 0_ms )
      ->add_invalidate( CACHE_AUTO_ATTACK_SPEED )
      ->add_invalidate( CACHE_PET_DAMAGE_MULTIPLIER );

  buffs.wallop = 
    make_buff( this, "wallop", talents.wallop_buff )
      ->set_default_value_from_effect( 1 );

  buffs.grenade_juggler = 
    make_buff( this, "grenade_juggler", talents.grenade_juggler_buff )
      ->set_stack_change_callback(
        [ this ]( buff_t*, int, int ) {
          cooldowns.wildfire_bomb->adjust_recharge_multiplier();
        } );

  buffs.wildfire_imbuement = 
    make_buff( this, "wildfire_imbuement", talents.wildfire_imbuement_buff );

  buffs.raptor_swipe = 
    make_buff( this, "raptor_swipe", talents.raptor_swipe_buff );

  buffs.shrapnel_bomb = 
    make_buff( this, "shrapnel_bomb", talents.shrapnel_bomb_buff )
      ->set_default_value( talents.shrapnel_bomb_buff->effectN( 1 ).resource( RESOURCE_FOCUS ) )
      ->set_tick_callback( [ this ]( buff_t* b, int, timespan_t ) {
        resource_gain( RESOURCE_FOCUS, b->check_value(), gains.shrapnel_bomb );
      } );

  // Pet family buffs

  buffs.endurance_training =
    make_buff( this, "endurance_training", find_spell( 264662 ) )
      -> set_default_value_from_effect( 2 )
      -> set_stack_change_callback(
          []( buff_t* b, int old, int cur ) {
            player_t* p = b -> player;
            if ( cur == 0 )
              p -> resources.initial_multiplier[ RESOURCE_HEALTH ] /= 1 + b -> default_value;
            else if ( old == 0 )
              p -> resources.initial_multiplier[ RESOURCE_HEALTH ] *= 1 + b -> default_value;
            p -> recalculate_resource_max( RESOURCE_HEALTH );
          } );

  buffs.pathfinding =
    make_buff( this, "pathfinding", find_spell( 264656 ) )
      -> set_default_value_from_effect( 2 )
      -> add_invalidate( CACHE_RUN_SPEED );

  buffs.predators_thirst =
    make_buff( this, "predators_thirst", find_spell( 264663 ) )
      -> set_default_value_from_effect( 2 )
      -> add_invalidate( CACHE_LEECH );

  // Tier Set Bonuses
  
  buffs.cobra_fang =
    make_buff( this, "cobra_fang", tier_set.mid_s2_bm_4pc_buff )
      ->set_chance( tier_set.mid_s2_bm_4pc.ok() );

  buffs.void_claws =
    make_buff( this, "void_claws", tier_set.mid_s3_bm_void_claws )
      ->set_chance( tier_set.mid_s3_bm_2pc.ok() )
      ->set_stack_change_callback( [ this ]( buff_t*, int, int ) {
        if ( tier_set.mid_s3_bm_4pc.ok() )
          cooldowns.kill_command->adjust_recharge_multiplier();
      } );

  // Hero Talents

  buffs.howl_of_the_pack_leader_wyvern = 
    make_buff( this, "howl_of_the_pack_leader_wyvern", talents.howl_of_the_pack_leader_wyvern_ready_buff )
      ->set_stack_change_callback(
        [ this ]( buff_t*, int, int cur ) {
          if ( cur == 0 && !buffs.howl_of_the_pack_leader_cooldown->check() )
            buffs.howl_of_the_pack_leader_cooldown->trigger();
        } );

  buffs.howl_of_the_pack_leader_boar = 
    make_buff( this, "howl_of_the_pack_leader_boar", talents.howl_of_the_pack_leader_boar_ready_buff )
      ->set_stack_change_callback(
        [ this ]( buff_t*, int, int cur ) {
          if ( cur == 0 && !buffs.howl_of_the_pack_leader_cooldown->check() )
            buffs.howl_of_the_pack_leader_cooldown->trigger();
        } );

  buffs.howl_of_the_pack_leader_bear = 
    make_buff( this, "howl_of_the_pack_leader_bear", talents.howl_of_the_pack_leader_bear_ready_buff )
      ->set_stack_change_callback(
        [ this ]( buff_t*, int, int cur ) {
          if ( cur == 0 && !buffs.howl_of_the_pack_leader_cooldown->check() )
            buffs.howl_of_the_pack_leader_cooldown->trigger();
        } );

  buffs.howl_of_the_pack_leader_cooldown = 
    make_buff( this, "howl_of_the_pack_leader_cooldown", talents.howl_of_the_pack_leader_cooldown_buff )
      ->set_stack_change_callback(
        [ this ]( buff_t*, int, int cur ) {
          if ( cur == 0 )
            trigger_howl_of_the_pack_leader();
        } );

  buffs.wyverns_cry = 
    make_buff( this, "wyverns_cry", talents.howl_of_the_pack_leader_wyvern_buff )
      ->set_default_value_from_effect( 1 )
      ->add_invalidate( CACHE_PET_DAMAGE_MULTIPLIER )
      ->set_stack_change_callback(
        [ this ]( buff_t*, int, int cur ) {
          // Expiration only because...
          if ( cur == 0 ) 
          {
            state.fury_of_the_wyvern_extension = 0_s;
            state.fury_of_the_wyvern_extendable = false;
          }
          // ...Wyvern's Cry starts at a variable stack count
          else if ( cur == as<int>( talents.howl_of_the_pack_leader->effectN( 3 ).base_value() ) ) 
          {
            state.fury_of_the_wyvern_extendable = talents.fury_of_the_wyvern.ok();
          }
        } );

  buffs.hogstrider =
    make_buff( this, "hogstrider", talents.hogstrider_buff )
      ->set_default_value_from_effect( 1 );

  buffs.stampede_incoming = 
    make_buff( this, "stampede_incoming", talents.stampede_incoming_buff )
      ->set_default_value_from_effect( 1 );

  buffs.stampede = 
        make_buff( this, "stampede", talents.stampede_trigger );
  
  buffs.stargazer = 
    make_buff( this, "stargazer", talents.stargazer_buff )
      ->set_default_value_from_effect( 1 )
      ->set_stack_behavior( buff_stack_behavior::ASYNCHRONOUS );

  buffs.moonlight_chakram = 
    make_buff( this, "moonlight_chakram", talents.moonlight_chakram_buff );

  buffs.withering_fire =
    make_buff( this, "withering_fire", talents.withering_fire_buff );

  buffs.wailing_arrow = 
    make_buff( this, "wailing_arrow", talents.wailing_arrow_buff );
}

void hunter_t::init_gains()
{
  player_t::init_gains();

  gains.legacy_aspect_of_the_wild = get_gain( "Aspect of the Wild" );
  gains.barbed_shot               = get_gain( "Barbed Shot" );
  gains.pack_tactics              = get_gain( "Pack Tactics" );
  gains.invigorating_pulse        = get_gain( "Invigorating Pulse" );
  gains.serpentine_strikes        = get_gain( "Serpentine Strikes" );
  gains.lethal_barbs              = get_gain( "Lethal Barbs" );
  gains.shrapnel_bomb             = get_gain( "Shrapnel Bomb" );
  gains.legacy_nesingwarys_apparatus = get_gain( "Nesingwary's Trapping Apparatus" );
}

// BracketSim legacy compatibility: Nesingwary's Trapping Apparatus (7004).
// Effect 2 of spell 336744 is +100% focus generation for five seconds.
// Shadowlands multiplied energize amounts because its Hunter model routed
// focus through them; Midnight regenerates focus passively, so the same
// multiplier belongs here instead. The buff carries the value read off its own
// effect 2, so no number is written down.
double hunter_t::resource_regen_per_second( resource_e r ) const
{
  double rps = player_t::resource_regen_per_second( r );

  if ( r == RESOURCE_FOCUS )
    rps *= 1.0 + buffs.legacy_nesingwarys_apparatus->check_value();

  return rps;
}

void hunter_t::init_position()
{
  player_t::init_position();

  if ( specialization() == HUNTER_SURVIVAL )
  {
    base.position = POSITION_BACK;
    position_str = util::position_type_string( base.position );
  }
  else
  {
    if ( base.position == POSITION_FRONT )
    {
      base.position = POSITION_RANGED_FRONT;
      position_str = util::position_type_string( base.position );
    }
    else if ( initial.position == POSITION_BACK )
    {
      base.position = POSITION_RANGED_BACK;
      position_str = util::position_type_string( base.position );
    }
  }

  sim -> print_debug( "{}: Position adjusted to {}", name(), position_str );
}

void hunter_t::init_procs()
{
  player_t::init_procs();

  if ( talents.dire_command.ok() )
    procs.dire_command = get_proc( "Dire Command" );

  if ( talents.snakeskin_quiver.ok() )
    procs.snakeskin_quiver = get_proc( "Snakeskin Quiver" );

  if ( talents.deathblow_buff.ok() )
    procs.deathblow = get_proc( "Deathblow" );

  if ( talents.sentinels_mark.ok() )
    procs.eagles_mark = get_proc( "Sentinel's Mark" );
  else if ( specs.spotters_mark_data.ok() )
    procs.eagles_mark = get_proc( "Spotter's Mark" );

  procs.windrunner_quiver = get_proc( "Windrunner Quiver" );

  if ( talents.dire_beast_summon.ok() )
    procs.dire_beast_spawn = get_proc( "Dire Beast" );

  if ( talents.corpsecaller_minion_summon.ok() )
    procs.dark_minion_spawn = get_proc( "Dark Minion" );

  if ( talents.corpsecaller_hound_summon.ok() )
    procs.dark_hound_spawn = get_proc( "Dark Hound" );
}

void hunter_t::init_rng()
{
  player_t::init_rng();

  rppm.wildfire_imbuement       = get_rppm( "Wildfire Imbuement", talents.wildfire_imbuement );

  rppm.lethal_barbs             = get_rppm( "Lethal Barbs", talents.lethal_barbs );
  
  rppm.corpsecaller             = get_rppm( "Corpsecaller", talents.corpsecaller );
  rppm.let_fly                  = get_rppm( "Let Fly", tier_set.mid_s1_mm_4pc );
  rppm.void_claws               = get_rppm( "Void Claws", tier_set.mid_s3_bm_2pc );

  accumulated_rng.dire_command  = get_accumulated_rng( "Dire Command", prd::find_constant( talents.dire_command->effectN( 1 ).percent() ) );
}

void hunter_t::init_scaling()
{
  player_t::init_scaling();

  scaling -> disable( STAT_STRENGTH );
}

void hunter_t::init_assessors()
{
  player_t::init_assessors();
}

void hunter_t::init_action_list()
{
  if ( main_hand_weapon.group() == WEAPON_RANGED )
  {
    const weapon_e type = main_hand_weapon.type;
    if ( type != WEAPON_BOW && type != WEAPON_CROSSBOW && type != WEAPON_GUN )
    {
      if ( specialization() == HUNTER_SURVIVAL )
      {
        sim->error( "{} does not have a proper weapon type at the Main Hand slot: {}.", *this,
                    util::weapon_subclass_string( items[ main_hand_weapon.slot ].parsed.data.item_subclass ) );
      }
      else
      {
        throw sc_initialization_error(
          fmt::format( "{} does not have a proper weapon type at the Main Hand slot: {}.", *this,
                       util::weapon_subclass_string( items[ main_hand_weapon.slot ].parsed.data.item_subclass ) ) );
      }
    }
  }

  if ( specialization() == HUNTER_SURVIVAL )
  {
    const weapon_e mh_group = main_hand_weapon.group();
    if ( mh_group != WEAPON_2H && mh_group != WEAPON_1H && mh_group != WEAPON_SMALL )
      sim->error( "Player {} does not have a proper weapon at the Main Hand slot: {}.", name(), main_hand_weapon.type );

    if ( off_hand_attack )
    {
      const weapon_e oh_group = off_hand_weapon.group();
      if ( oh_group != WEAPON_1H && oh_group != WEAPON_SMALL )
        sim->error( "Player {} does not have a proper weapon at the Off Hand slot: {}.", name(), off_hand_weapon.type );
    }
  }

  if ( action_list_str.empty() )
  {
    clear_action_priority_lists();

    switch ( specialization() )
    {
    case HUNTER_BEAST_MASTERY:
      if ( is_ptr() )
        hunter_apl::beast_mastery_ptr( this );
      else
        hunter_apl::beast_mastery( this );
      break;
    case HUNTER_MARKSMANSHIP:
      if ( is_ptr() )
        hunter_apl::marksmanship_ptr( this );
      else
        hunter_apl::marksmanship( this );
      break;
    case HUNTER_SURVIVAL:
      if ( is_ptr() )
        hunter_apl::survival_ptr( this );
      else
        hunter_apl::survival( this );
      break;
    default:
      get_action_priority_list( "default" ) -> add_action( "arcane_shot" );
      break;
    }

    use_default_action_list = true;
  }

  player_t::init_action_list();
}

void hunter_t::init_blizzard_action_list()
{
  action_priority_list_t* default_ = get_action_priority_list( "default" );
  // Added before generating the other action lists so its always the highest priority and gets executed at the start of combat.
  default_->add_action( specialization() == HUNTER_SURVIVAL ? "auto_attack" : "auto_shot" );

  player_t::init_blizzard_action_list();

  action_priority_list_t* precombat = get_action_priority_list( "precombat" );
  switch ( specialization() )
  {
    case HUNTER_MARKSMANSHIP:
      precombat->add_action( "summon_pet,if=talent.unbreakable_bond" );
      break;
    default:
      precombat->add_action( "summon_pet" );
      break;
  }

  action_priority_list_t* cooldowns = get_action_priority_list( "cooldowns" );
  switch ( specialization() )
  {
    case HUNTER_BEAST_MASTERY:
      break;
    case HUNTER_MARKSMANSHIP:
      cooldowns->add_action( "trueshot" );
      break;
    case HUNTER_SURVIVAL:
      cooldowns->add_action( "takedown" );
      break;
    default:
      break;
  }
}

parsed_assisted_combat_rule_t hunter_t::parse_assisted_combat_rule( const assisted_combat_rule_data_t& rule,
                                                const assisted_combat_step_data_t& step ) const
{
  return player_t::parse_assisted_combat_rule( rule, step );
}

std::vector<std::string> hunter_t::action_names_from_spell_id( unsigned int spell_id ) const
{
  if ( spell_id == 53351 )
  {
    return { "kill_shot", "black_arrow" };
  }

  if( spell_id == 19574 )
  {
    return { "bestial_wrath", "wailing_arrow" };
  }

  return player_t::action_names_from_spell_id( spell_id );
}

void hunter_t::parse_assisted_combat_step( const assisted_combat_step_data_t& step, action_priority_list_t* assisted_combat )
{
  // Revive Pet is not an action relevant for SimC, so we don't add it to the assisted combat list.
  if ( step.spell_id == 982 )
  {
    return;
  }

  return player_t::parse_assisted_combat_step( step, assisted_combat );
}

void hunter_t::init_special_effects()
{
  player_t::init_special_effects();

  if ( talents.bullseye.ok() )
  {
    struct bullseye_cb_t : public dbc_proc_callback_t
    {
      double threshold;

      bullseye_cb_t( const special_effect_t& e, double threshold ) : dbc_proc_callback_t( e.player, e ),
        threshold( threshold )
      {
      }

      void trigger( const proc_data_t& data, player_t* t, action_state_t* s, proc_trigger_type_e type ) override
      {
        if ( t -> health_percentage() >= threshold )
          return;

        dbc_proc_callback_t::trigger( data, t, s, type );
      }
    };

    auto const effect = new special_effect_t( this );
    effect -> name_str = "bullseye";
    effect -> spell_id = talents.bullseye -> id();
    effect -> custom_buff = buffs.bullseye;
    effect -> proc_flags2_ = PF2_ALL_HIT;
    special_effects.push_back( effect );

    auto cb = new bullseye_cb_t( *effect, talents.bullseye -> effectN( 1 ).base_value() );
    cb -> initialize();
  }

  if ( talents.master_marksman.ok() )
  {
    struct master_marksman_cb_t : public dbc_proc_callback_t
    {
      hunter_t* owner;
      action_t* bleed;

      master_marksman_cb_t( const special_effect_t& e, hunter_t* p, action_t* bleed ) : dbc_proc_callback_t( e.player, e ),
        owner( p ), bleed( bleed )
      {
      }

      void execute( const spell_data_t* spell, player_t* t, action_state_t* s ) override
      {
        if ( !t || !s )
          return;

        const bool aimed_shot_crit = s->action && s->action->data().id() == owner->talents.aimed_shot->id();
        double bleed_amount = 0;

        if ( aimed_shot_crit && owner->talents.blood_fletching.ok() )
        {
          bleed_amount = owner->talents.blood_fletching->effectN( 1 ).percent();
        }
        else
        {
          bleed_amount = owner->talents.master_marksman->effectN( 1 ).percent();
        }

        dbc_proc_callback_t::execute( spell, t, s );

        double amount = s->result_amount * bleed_amount;
        if ( amount > 0 )
          residual_action::trigger( bleed, t, amount );
      }
    };

    auto const effect = new special_effect_t( this );
    effect -> name_str = "master_marksman";
    effect -> spell_id = talents.master_marksman->id();
    effect -> proc_flags2_ = PF2_CRIT;
    special_effects.push_back( effect );

    auto cb = new master_marksman_cb_t( *effect, this, new attacks::master_marksman_t( this ) );
    cb -> initialize();
  }

  if ( talents.blood_fletching.ok() )
  {
    struct blood_fletching_damage_cb_t : public dbc_proc_callback_t
    {
      hunter_t* owner;
      action_t* damage;

      blood_fletching_damage_cb_t( const special_effect_t& e, hunter_t* p, action_t* a )
        : dbc_proc_callback_t( e.player, e ), owner( p ), damage( a )
      {
      }

      void execute( const spell_data_t* spell, player_t* t, action_state_t* s ) override
      {
        if ( !t || !s || !owner->get_target_data( t )->debuffs.blood_fletching->check() )
          return;

        dbc_proc_callback_t::execute( spell, t, s );
        damage->execute_on_target( t );
      }
    };

    auto const damage_effect = new special_effect_t( this );
    damage_effect->name_str = "blood_fletching";
    damage_effect->spell_id = talents.blood_fletching->id();
    damage_effect->proc_flags2_ = PF2_ALL_HIT | PF2_PERIODIC_DAMAGE;
    special_effects.push_back( damage_effect );
    auto damage_cb = new blood_fletching_damage_cb_t( *damage_effect, this, new attacks::blood_fletching_damage_t( this ) );
    damage_cb->initialize();
  }
}

void hunter_t::init_finished()
{
  // BracketSim legacy compatibility: Call of the Wild shortens the Aspects and
  // Trueshot. Done here rather than in init_spells because each action sets its
  // own cooldown duration in its constructor, which runs later.
  if ( shadowlands_legacy.call_of_the_wild )
  {
    double pct = find_spell( 336742 )->effectN( 1 ).percent();
    // 12 Nov 2026 (the author "do all 7", genuine spells only): the tooltip names the Aspects, Trueshot (MM) and
    // Coordinated Assault (SV) - Bestial Wrath was a stand-in for Beast Mastery's removed Aspect of the Wild and is
    // gone. Beast Mastery's remaining Aspects (Cheetah, Turtle) deal no damage, so on Beast Mastery it does nothing.
    if ( cooldowns.trueshot )
      cooldowns.trueshot->duration *= 1.0 + pct;
    // Survival's Coordinated Assault, named in the same tooltip (23 Oct 2026: it was left out).
    if ( auto ca = find_action( "coordinated_assault" ) )
      ca->cooldown->duration *= 1.0 + pct;
  }

  player_t::init_finished();
}


// BracketSim legacy compatibility: Vision of Perfection (Heart of Azeroth major
// essence). The engine procs it and calls this; each spec fires its signature
// cooldown early, at the fraction of its duration the essence grants.
// BracketSim legacy compatibility: Secrets of the Unblinking Vigil refunds an
// Aimed Shot charge whenever Trick Shots is gained, from any source.
void hunter_t::trigger_legacy_unblinking_vigil()
{
  if ( !shadowlands_legacy.secrets_of_the_unblinking_vigil )
    return;

  if ( rng().roll( find_spell( 336878 )->effectN( 1 ).percent() ) )
  {
    cooldowns.aimed_shot->reset( true );
    buffs.legacy_secrets_of_the_unblinking_vigil->trigger();
  }
}

void hunter_t::vision_of_perfection_proc()
{
  auto essence = find_azerite_essence( "Vision of Perfection" );
  if ( !essence.enabled() )
    return;

  double mult = essence.spell( 1u )->effectN( 1 ).percent() +
                essence.spell( 2u, essence_spell::UPGRADE )->effectN( 1 ).percent();

  // The live 12.1.0.69587 a test character log records Vision of Perfection
  // applying Aspect of the Wild (193530) and Primal Instincts (279810)
  // together. Do not substitute the modern Bestial Wrath cooldown here.
  if ( specialization() == HUNTER_BEAST_MASTERY )
  {
    if ( mult <= 0 )
      return;

    const timespan_t dur = 20_s * mult;
    if ( legacy_azerite.primal_instincts.ok() )
    {
      cooldowns.barbed_shot->adjust( -cooldown_t::cooldown_duration( cooldowns.barbed_shot ) * mult );
      if ( buffs.primal_instincts->check() )
        buffs.primal_instincts->extend_duration( dur );
      else
        buffs.primal_instincts->trigger( 1, buff_t::DEFAULT_VALUE(), -1.0, dur );
    }

    if ( buffs.legacy_aspect_of_the_wild->check() )
      buffs.legacy_aspect_of_the_wild->extend_duration( dur );
    else
      buffs.legacy_aspect_of_the_wild->trigger( 1, buff_t::DEFAULT_VALUE(), -1.0, dur );
    return;
  }

  buff_t* window = nullptr;
  switch ( specialization() )
  {
    case HUNTER_MARKSMANSHIP:
      window = buffs.trueshot;
      break;
    case HUNTER_SURVIVAL:
      // BracketSim legacy (12 Nov 2026, the author: "it should use what it genuinely says"): Coordinated Assault (297736).
      window = buffs.legacy_coordinated_assault;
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

void hunter_t::reset()
{
  player_t::reset();

  // Active
  pets.main = nullptr;
  state = {};
}

void hunter_t::merge( player_t& other )
{
  player_t::merge( other );

  cd_waste.merge( static_cast<hunter_t&>( other ).cd_waste );
}

void hunter_t::arise()
{
  player_t::arise();
}

void hunter_t::combat_begin()
{
  if ( talents.bloodseeker.ok() && sim -> player_no_pet_list.size() > 1 )
  {
    make_repeating_event( *sim, 1_s, [ this ] { trigger_bloodseeker_update(); } );
  }

  if ( talents.outland_venom.ok() )
    make_repeating_event( *sim, talents.outland_venom_debuff->effectN( 2 ).period(),
                          [ this ] { trigger_outland_venom_update(); } );

  buffs.howl_of_the_pack_leader_cooldown->trigger();

  player_t::combat_begin();
}

bool hunter_t::validate_actor()
{
  return true;
}

void hunter_t::datacollection_begin()
{
  if ( active_during_iteration )
    cd_waste.datacollection_begin();

  player_t::datacollection_begin();
}

void hunter_t::datacollection_end()
{
  if ( requires_data_collection() )
    cd_waste.datacollection_end();

  player_t::datacollection_end();
}

double hunter_t::composite_attribute_multiplier( attribute_e attr ) const
{
  double m = player_t::composite_attribute_multiplier( attr );

  if ( attr == ATTR_AGILITY )
  {
    if ( talents.lunge.ok() && dual_wield() )
    {
      // TODO confirm if the dual-wield bonus is additive or multiplicative, assuming the latter for now.
      m *= 1 + talents.lunge->effectN( 3 ).percent();
    }
  }

  return m;
}

double hunter_t::composite_melee_crit_chance() const
{
  double crit = player_t::composite_melee_crit_chance();

  if ( buffs.trueshot->check() )
    crit += talents.trueshot->effectN( 3 ).percent();

  return crit;
}

double hunter_t::composite_spell_crit_chance() const
{
  double crit = player_t::composite_spell_crit_chance();

  if ( buffs.trueshot->check() )
    crit += talents.trueshot->effectN( 3 ).percent();

  return crit;
}

double hunter_t::composite_rating_multiplier( rating_e r ) const
{
  double rm = player_t::composite_rating_multiplier( r );

  return rm;
}

double hunter_t::composite_melee_auto_attack_speed() const
{
  double s = player_t::composite_melee_auto_attack_speed();

  if ( buffs.bloodseeker->check() )
    s /= 1 + buffs.bloodseeker->check_stack_value();

  // Only need to apply here as the pet inherits this bonus.
  if ( buffs.takedown->check() )
    s /= 1 + talents.takedown->effectN( 4 ).percent();

  return s;
}

double hunter_t::composite_player_critical_damage_multiplier( const action_state_t* s, school_e school ) const
{
  double m = player_t::composite_player_critical_damage_multiplier( s, school );

  if ( talents.penetrating_shots -> effectN( 1 ).has_common_school( school ) )
    m *= 1.0 + talents.penetrating_shots -> effectN( 2 ).percent() * cache.attack_crit_chance();

  return m;
}

double hunter_t::composite_player_multiplier( school_e school ) const
{
  double m = player_t::composite_player_multiplier( school );

  // BracketSim legacy compatibility: Strength of the Pack (conduit 224).
  if ( buffs.legacy_strength_of_the_pack )
    m *= 1.0 + buffs.legacy_strength_of_the_pack->check_value();

  // BracketSim legacy: Coordinated Assault (360952), +20% damage.
  if ( buffs.legacy_coordinated_assault )
    m *= 1.0 + buffs.legacy_coordinated_assault->check_value();

  return m;
}

// BracketSim legacy (27 Sep 2026): Resonating Arrow's +30% crit chance (upstream shadowlands).
double hunter_t::composite_player_target_crit_chance( player_t* target ) const
{
  double crit = player_t::composite_player_target_crit_chance( target );
  if ( buffs.legacy_resonating_arrow )
    crit += buffs.legacy_resonating_arrow->check_value();
  return crit;
}

double hunter_t::composite_player_target_multiplier( player_t* target, school_e school ) const
{
  double d = player_t::composite_player_target_multiplier( target, school );

  // BracketSim legacy (4 Oct 2026): Enfeebled Mark (conduit 137) while Resonating Arrow is up.
  if ( legacy_conduits.has( 137 ) && buffs.legacy_resonating_arrow && buffs.legacy_resonating_arrow->check() )
    d *= 1.0 + legacy_conduits.percent( 137 );

  // BracketSim legacy: Wild Mark (328275 effect 2), 5% more damage from the hunter while Wild Spirits is up.
  if ( buffs.legacy_wild_spirits )
    d *= 1 + buffs.legacy_wild_spirits->check_value();

  // BracketSim legacy: Death Chakram's debuff (325037 effect 2, physical only - misc value 0x1).
  if ( legacy_covenant.death_chakram->ok() )
  {
    auto dc = get_target_data( target )->debuffs.legacy_death_chakram;
    if ( dc->check() && dc->has_common_school( school ) )
      d *= 1 + dc->check_value();
  }

  return d;
}

double hunter_t::composite_player_pet_damage_multiplier( const action_state_t* s, bool guardian ) const
{
  double m = player_t::composite_player_pet_damage_multiplier( s, guardian );

  if ( mastery.master_of_beasts->ok() )
    m *= 1.0 + cache.mastery_value();

  if ( !guardian )
  {
    if ( mastery.spirit_bond->ok() )
      m *= 1.0 + cache.mastery_value() * ( 1 + mastery.spirit_bond_buff->effectN( 1 ).percent() );

    if ( buffs.takedown->check() )
      m *= 1 + talents.takedown->effectN( 3 ).percent();

    m *= 1 + buffs.summon_hati->check_value();
    m *= 1 + buffs.wyverns_cry->check_stack_value();
  }

  return m;
}

double hunter_t::composite_player_target_pet_damage_multiplier( player_t* target, bool guardian ) const
{
  double m = player_t::composite_player_target_pet_damage_multiplier( target, guardian );

  // BracketSim legacy: Death Chakram's debuff (325037 effects 3/4) for pets and guardians.
  if ( legacy_covenant.death_chakram->ok() )
    m *= 1 + get_target_data( target )->debuffs.legacy_death_chakram->check_value();

  // BracketSim legacy: Wild Mark (328275 effects 3/4), 5% more damage from the hunter's pets and guardians.
  if ( buffs.legacy_wild_spirits )
    m *= 1 + buffs.legacy_wild_spirits->check_value();

  return m;
}

double hunter_t::composite_leech() const
{
  double l = player_t::composite_leech();

  l += buffs.predators_thirst -> check_value();

  return l;
}

void hunter_t::invalidate_cache( cache_e c )
{
  player_t::invalidate_cache( c );

  switch ( c )
  {
  case CACHE_MASTERY:
    if ( sim -> distance_targeting_enabled && mastery.sniper_training.ok() )
    {
      // Marksman is a unique butterfly, since mastery changes the max range of abilities.
      // We need to regenerate every target cache.
      // XXX: Do we? We don't change action range anywhere.
      for ( action_t* action : action_list )
        action -> target_cache.is_valid = false;
    }
    if( specialization() == HUNTER_BEAST_MASTERY && mastery.master_of_beasts.ok() )
    {
      invalidate_cache( CACHE_PET_DAMAGE_MULTIPLIER );
      invalidate_cache( CACHE_GUARDIAN_DAMAGE_MULTIPLIER );
    }
    if( specialization() == HUNTER_SURVIVAL && mastery.spirit_bond.ok() )
    {
      invalidate_cache( CACHE_PET_DAMAGE_MULTIPLIER );
    }
    break;
  default: break;
  }
}

void hunter_t::regen( timespan_t periodicity )
{
  player_t::regen( periodicity );

  if ( resources.is_infinite( RESOURCE_FOCUS ) )
    return;
}

double hunter_t::resource_gain( resource_e type, double amount, gain_t* g, action_t* action )
{
  double actual_amount = player_t::resource_gain( type, amount, g, action );

  if ( action && type == RESOURCE_FOCUS && amount > 0 )
  {
    /**
     * If the gain event has an action specified we treat it as an "energize" effect.
     * Focus energize effects are a bit special in that they can grant only integral amounts
     * of focus flooring the total calculated amount.
     * That means we can't just simply multiply stuff and trigger gains in the presence of non-integral
     * mutipliers. Which Trueshot is, at 50%. We have to calculate the fully multiplied value, floor
     * that and distribute the amounts & gains accordingly.
     * To keep gains attribution "fair" we distribute the additional gain to all of the present
     * multipliers according to their "weight".
     */

    assert( g != player_t::gains.resource_regen[ type ] );

    std::array<std::pair<double, gain_t*>, 3> mul_gains;
    size_t mul_gains_count = 0;
    double mul_sum = 0;

    const double initial_amount = floor( amount );
    amount = initial_amount;

    const double additional_amount = floor( amount ) - initial_amount;
    if ( additional_amount > 0 )
    {
      for ( const auto& data : util::make_span( mul_gains ).subspan( 0, mul_gains_count ) )
        actual_amount += player_t::resource_gain( RESOURCE_FOCUS, additional_amount * ( data.first / mul_sum ), data.second, action );
    }
  }

  return actual_amount;
}

double hunter_t::matching_gear_multiplier( attribute_e attr ) const
{
  return player_t::matching_gear_multiplier( attr );
}

double hunter_t::stacking_movement_modifier() const
{
  double ms = player_t::stacking_movement_modifier();

  ms += buffs.pathfinding -> check_value();

  return ms;
}

void hunter_t::create_options()
{
  player_t::create_options();

  add_option( opt_bool( "hunter.legacy_shadowlands_enabled",
                        shadowlands_legacy.legacy_shadowlands_enabled ) );
  add_option( opt_string( "hunter.legacy_covenant", legacy_covenant.chosen ) );
  add_option( opt_string( "hunter.legacy_conduits", legacy_conduits.option ) );
  // Whether the rotation presses Rae'shalare's Wailing Arrow (default no - see the member). A measuring switch:
  // a two-second cast can cost more than it deals, and a player would then leave it alone.
  add_option( opt_bool( "hunter.legacy_raeshalare_press", legacy_raeshalare_press ) );
  add_option( opt_string( "summon_pet", options.summon_pet_str ) );
  add_option( opt_timespan( "hunter.pet_attack_speed", options.pet_attack_speed, 0.5_s, 4_s ) );
  add_option( opt_timespan( "hunter.pet_basic_attack_delay", options.pet_basic_attack_delay, 0_ms, 0.6_s ) );
  add_option( opt_bool( "max_prio_damage", options.max_prio_damage ) );
}

std::string hunter_t::create_profile( save_e stype )
{
  std::string profile_str = player_t::create_profile( stype );

  const options_t defaults{};
  auto print_option = [&] ( auto ref, util::string_view name ) {
    if ( std::invoke( ref, options ) != std::invoke( ref, defaults ) )
      fmt::format_to( std::back_inserter( profile_str ), "{}={}\n", name, std::invoke( ref, options ) );
  };

  print_option( &options_t::summon_pet_str, "summon_pet" );
  print_option( &options_t::pet_attack_speed, "hunter.pet_attack_speed" );
  print_option( &options_t::pet_basic_attack_delay, "hunter.pet_basic_attack_delay" );

  return profile_str;
}

void hunter_t::copy_from( player_t* source )
{
  player_t::copy_from( source );
  options = debug_cast<hunter_t*>( source ) -> options;
}

stat_e hunter_t::convert_hybrid_stat( stat_e s ) const
{
  // this converts hybrid stats that either morph based on spec or only work
  // for certain specs into the appropriate "basic" stats
  switch ( s )
  {
  case STAT_STR_AGI_INT:
  case STAT_AGI_INT:
  case STAT_STR_AGI:
    return STAT_AGILITY;
  case STAT_STR_INT:
    return STAT_NONE;
  case STAT_SPIRIT:
    return STAT_NONE;
  case STAT_BONUS_ARMOR:
    return STAT_NONE;
  default: return s;
  }
}

void hunter_t::moving()
{
  // Override moving() so that it doesn't suppress auto_shot and only interrupts the few shots that cannot be used while moving.
  if ( ( executing && !executing -> usable_moving() ) || ( channeling && !channeling -> usable_moving() ) )
    player_t::interrupt();
}

void hunter_t::acquire_target( retarget_source event, player_t* context )
{
  player_t::acquire_target( event, context );

  // When available targets change, force a re-check
  if ( talents.aspect_of_the_hydra.ok() )
    state.aspect_of_the_hydra_target = nullptr;
}

/* Report Extension Class
 * Here you can define class specific report extensions/overrides
 */
class hunter_report_t: public player_report_extension_t
{
public:
  hunter_report_t( hunter_t& player ):
    p( player )
  {
  }

  void html_customsection( report::sc_html_stream& os ) override
  {
    os << "\t\t\t\t<div class=\"player-section custom_section\">\n";

    cdwaste::print_html_report( p, p.cd_waste, os );

    os << "\t\t\t\t\t</div>\n";
  }
private:
  hunter_t& p;
};

// HUNTER MODULE INTERFACE ==================================================

struct hunter_module_t: public module_t
{
  hunter_module_t(): module_t( HUNTER ) {}

  player_t* create_player( sim_t* sim, util::string_view name, race_e r = RACE_NONE ) const override
  {
    auto  p = new hunter_t( sim, name, r );
    p -> report_extension = std::unique_ptr<player_report_extension_t>( new hunter_report_t( *p ) );
    return p;
  }

  bool valid() const override { return true; }

  void register_hotfixes() const override
  {
    // 2026-02-02: Radiant Edge is missing 10% from its base value
    hotfix::register_effect( "Hunter", "2026-02-02", "Radiant Edge Bonus", 1276513 )
        .field( "base_value" )
        .operation( hotfix::HOTFIX_SET )
        .modifier( 25 )
        .verification_value( 15 );
  }

  void register_actor_initializers( sim_t* ) const override {}
};

} // UNNAMED NAMESPACE

const module_t* module_t::hunter()
{
  static hunter_module_t m;
  return &m;
}
