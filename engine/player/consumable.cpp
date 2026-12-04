// ==========================================================================
// Dedmonwakeen's Raid DPS/TPS Simulator.
// Send questions to natehieter@gmail.com
// ==========================================================================

#include "consumable.hpp"

#include "action/heal.hpp"
#include "buff/buff.hpp"
#include "dbc/dbc.hpp"
#include "item/item.hpp"
#include "item/special_effect.hpp"
#include "player.hpp"
#include "player/unique_gear.hpp"
#include "sc_enums.hpp"
#include "sim/cooldown.hpp"
#include "sim/expressions.hpp"
#include "sim/sim.hpp"
#include "util/rng.hpp"
#include "util/static_map.hpp"
#include "util/string_view.hpp"
#include "legacy_conduits.hpp"

#include <string>

namespace
{  // UNNAMED NAMESPACE

// Find a consumable of a given subtype, see data_enum.hh for type values.
// Returns 0 if not found.
const dbc_item_data_t* find_consumable( const dbc_t& dbc, std::string_view name_str, item_subclass_consumable type )
{
  if ( name_str.empty() )
  {
    return nullptr;
  }

  std::string_view name;
  int quality = 0;

  // parse string for profession revamp rank suffix. name without a suffix will default to rank 1.
  auto r_pos = name_str.find_last_of( '_' );
  if ( r_pos != std::string::npos && r_pos == name_str.size() - 2 &&
       util::is_number( name_str.substr( r_pos + 1, 1 ) ) )
  {
    name = name_str.substr( 0, r_pos );
    quality = util::to_int( name_str.substr( r_pos + 1, 1 ) );
  }
  else
  {
    name = name_str;
  }

  // Poor man's longest matching prefix!
  if ( auto item = &dbc::find_consumable( type, dbc.ptr, [ name, quality ]( const dbc_item_data_t* i ) {
    auto n = util::tokenize_fn( i->name ? i->name : "unknown" );
    if ( util::str_in_str_ci( n, name ) )
    {
      auto q = i->crafting_quality;
      return q == quality || ( !quality && q == 1 );
    }

    return false;
  } ); item->id != 0 )
  {
    return item;
  }

  return nullptr;
}

// ==========================================================================
// Elixirs (DBC-backed)
// ==========================================================================
//
// Upstream models exactly two elixirs, both from Mists, in a hardcoded table:
// mantid (256 bonus armor) and mad_hozen (85 crit).  Every other elixir in the
// game was unsimulatable, which at these brackets means the entire Cataclysm
// alchemy line - Ghost Elixir, Elixir of the Naga, Elixir of the Master - that
// a level 30 twink drinks instead of a flask.
//
// This is the flask implementation with ITEM_SUBCLASS_ELIXIR in place of
// ITEM_SUBCLASS_FLASK.  Any elixir item whose effect resolves to a stat buff
// now works, and scales with the character's level the way a flask does.

// BracketSim giftarthas1204 (4 Dec 2026, the author: "make the engine aware of battle elixir and guardian elixir because then
// that means people can use things like ghost elixir + gift of arthas"): elixir= may name two elixirs, a battle and a
// guardian one, joined by "/". Each game-data elixir gets its own action (slot 0, slot 1). gift_of_arthas has no game data
// in the engine and is not an action: player_t::assess_damage runs it.
static std::vector<std::string> dbc_elixir_names( const player_t* p )
{
  std::vector<std::string> out;
  for ( const auto& n : util::string_split<std::string>( p->elixir_str, "/" ) )
    if ( !n.empty() && !util::str_compare_ci( n, "gift_of_arthas" ) )
      out.push_back( n );
  return out;
}

struct elixir_base_t : public dbc_consumable_base_t
{
  bool guardian;
  unsigned slot = 0;    // which name in elixir= this action drinks
  bool usable = false;  // has a buff and is not a second elixir of the same kind

  elixir_base_t( player_t* p, std::string_view name, std::string_view options_str = "" )
    : dbc_consumable_base_t( p, name ), guardian( false )
  {
    parse_options( options_str );
    type = ITEM_SUBCLASS_ELIXIR;
  }

  // Elixirs are the flask slot by another name, so the sim-wide switch that
  // turns flasks off turns these off with them.
  //
  // An empty name is DISABLED, not an error. Flasks and food have a class
  // module default to fall back on and elixirs have none, so a profile that
  // never mentions an elixir arrived here with nothing to look up and the
  // lookup failure ended the whole simulation with "Unable to find consumable".
  bool disabled_consumable() const override
  {
    return dbc_consumable_base_t::disabled_consumable() || !sim->allow_flasks
        || consumable_name.empty();
  }

  std::string consumable_default() const override
  {
    if ( player->elixir_str.empty() )
      return {};
    if ( util::str_compare_ci( player->elixir_str, "disabled" ) )
      return slot == 0 ? player->elixir_str : std::string();
    auto names = dbc_elixir_names( player );
    return slot < names.size() ? names[ slot ] : std::string();
  }

  // Elixirs carry the same reverse mapping flasks do: the effect's trigger
  // spell points back at the spell that creates the item, which the dbc-backed
  // special effect system otherwise reads as the triggering spell.
  special_effect_t* create_special_effect() override
  {
    auto e = dbc_consumable_base_t::create_special_effect();
    e->trigger_spell_id = driver()->id();
    return e;
  }

  // Battle or Guardian is written only in the description text - there is no
  // flag for it in item or spell data, and the two share an item subclass.
  // Reading the text is exact where it is present; the stat fallback is for
  // the handful of elixirs with no description row.
  bool is_guardian() const
  {
    const char* desc = player->dbc->spell_text( driver()->id() ).desc();
    if ( desc )
    {
      if ( util::str_in_str_ci( desc, "Guardian Elixir" ) )
        return true;
      if ( util::str_in_str_ci( desc, "Battle Elixir" ) )
        return false;
    }

    auto buff = dynamic_cast<stat_buff_t*>( consumable_buff );
    if ( !buff )
      return false;

    // Nothing but armour, health and avoidance means nothing that moves
    // damage, which is what a guardian elixir is.
    return range::all_of( buff->stats, []( const stat_buff_t::buff_stat_t& s ) {
      return s.stat == STAT_ARMOR || s.stat == STAT_BONUS_ARMOR || s.stat == STAT_STAMINA ||
             s.stat == STAT_MAX_HEALTH || s.stat == STAT_DODGE_RATING || s.stat == STAT_PARRY_RATING;
    } );
  }

  void init() override
  {
    dbc_consumable_base_t::init();

    // Gift of Arthas: armed once per player, its debuff made on every enemy now (buffs are made before the fight). Before
    // the background return: with elixir=gift_of_arthas alone, slot 0 has no game-data elixir and is disabled.
    if ( slot == 0 && sim->allow_flasks && util::str_in_str_ci( player->elixir_str, "gift_of_arthas" ) )
    {
      player->gift_of_arthas = true;
      for ( auto t : sim->target_list )
        if ( !t->gift_of_arthas_debuff )
          t->gift_of_arthas_debuff = make_buff( t, "gift_of_arthas" )
                                         ->set_duration( timespan_t::from_seconds( 180 ) )
                                         ->set_max_stack( 1 );
    }

    if ( background )
      return;

    if ( auto buff = dynamic_cast<stat_buff_t*>( consumable_buff ) )
    {
      guardian = is_guardian();
      auto& held = guardian ? player->consumables.guardian_elixir : player->consumables.battle_elixir;
      if ( held )
      {
        sim->error( "{} names two {} elixirs; only the first is used.", player->name(), guardian ? "guardian" : "battle" );
        return;
      }
      held   = buff;
      usable = true;
    }
  }

  bool ready() override
  {
    // A flask and an elixir do not stack.  The flask is applied first on
    // arise, so a profile naming both keeps the flask.
    if ( player->consumables.flask && player->consumables.flask->check() )
      return false;

    if ( guardian && player->consumables.guardian_elixir && player->consumables.guardian_elixir->check() )
      return false;

    if ( !guardian && player->consumables.battle_elixir && player->consumables.battle_elixir->check() )
      return false;

    return dbc_consumable_base_t::ready();
  }
};

struct elixir_t : public elixir_base_t
{
  elixir_t( player_t* p, std::string_view options_str = "", unsigned s = 0 )
    : elixir_base_t( p, s == 0 ? "elixir" : "elixir2", options_str )
  {
    slot = s;
  }
};

// ==========================================================================
// Mana Potion
// ==========================================================================

struct mana_potion_t : public action_t
{
  int trigger;
  int min;
  int max;

  mana_potion_t( player_t* p, util::string_view options_str )
    : action_t( ACTION_USE, "mana_potion", p ), trigger( 0 ), min( 0 ), max( 0 )
  {
    add_option( opt_int( "min", min ) );
    add_option( opt_int( "max", max ) );
    add_option( opt_int( "trigger", trigger ) );
    parse_options( options_str );

    if ( max <= 0 ) max = trigger;

    if ( min < 0 ) min = 0;
    if ( max < 0 ) max = 0;
    if ( min > max ) std::swap( min, max );

    if ( max <= 0 )
    {
      struct potion_entry_t { int level, value; };
      potion_entry_t entries[] = { { 0, 1800 },
                                   { 68, 2400 },
                                   { 80, 4300 },
                                   { 85, 10000 },
                                   { 86, 30001 },};
      for ( const auto& entry : entries )
      {
        min = max = entry.value;
        if ( player->level() > entry.level )
        {
          break;
        }
      }
    }

    assert( max > 0 );

    if ( trigger <= 0 ) trigger = max;
    assert( max > 0 && trigger > 0 );

    trigger_gcd = timespan_t::zero();
    harmful = false;
  }

  void execute() override
  {
    sim->print_log( "{} uses Mana potion", player->name() );
    double gain_mana = rng().range( min, max );
    player->resource_gain( RESOURCE_MANA, gain_mana, gain );
    player->potion_used = true;
  }

  bool ready() override
  {
    if ( player->potion_used )
      return false;

    if ( ( player->resources.max[ RESOURCE_MANA ] - player->resources.current[ RESOURCE_MANA ] ) < trigger )
      return false;

    return action_t::ready();
  }
};

// ==========================================================================
// Health Stone
// ==========================================================================

struct health_stone_t : public heal_t
{
  int charges;

  health_stone_t( player_t* p, util::string_view options_str ) : heal_t( "health_stone", p ), charges( 3 )
  {
    add_option( opt_float( "pct_heal", base_pct_heal ) );
    parse_options( options_str );

    cooldown->duration = 2_min;
    trigger_gcd = 0_ms;

    harmful = false;
    may_crit = true;

    base_pct_heal = 0.2;

    target = player;
  }

  void reset() override
  {
    charges = 3;
  }

  void execute() override
  {
    assert( charges > 0 );
    --charges;
    heal_t::execute();
  }

  bool ready() override
  {
    if ( charges <= 0 )
      return false;

    if ( !if_expr )
    {
      if ( player->resources.pct( RESOURCE_HEALTH ) > ( 1 - base_pct_heal ) )
        return false;
    }

    return action_t::ready();
  }
};

// ==========================================================================
// Flasks (DBC-backed)
// ==========================================================================

struct flask_base_t : public dbc_consumable_base_t
{
  flask_base_t( player_t* p, std::string_view name, std::string_view options_str = "" ) : dbc_consumable_base_t(p, name)
  {
    parse_options( options_str );
    type = ITEM_SUBCLASS_FLASK;
  }

  bool disabled_consumable() const override
  {
    return dbc_consumable_base_t::disabled_consumable() || !sim->allow_flasks;
  }

  // Figure out the default consumable for flasks
  std::string consumable_default() const override
  {
    if ( !player->flask_str.empty() )
    {
      return player->flask_str;
    }
    // Class module default, if defined
    else if ( !player->default_flask().empty() )
    {
      return player->default_flask();
    }

    return {};
  }

  // Flasks (starting from legion it seems) have a reverse mapping to the spell that creates them in
  // the effect's trigger spell. This confuses the dbc-backed special effect system into thinking
  // that's the triggering spell, so let's override trigger spell here, presuming that the flasks
  // are simple stat buffs.
  special_effect_t* create_special_effect() override
  {
    auto e = dbc_consumable_base_t::create_special_effect();
    e->trigger_spell_id = driver()->id();
    return e;
  }

  void init() override
  {
    dbc_consumable_base_t::init();

    if ( !background )
    {
      player->consumables.flask = consumable_buff;
    }
  }

  void initialize_consumable() override
  {
    dbc_consumable_base_t::initialize_consumable();

    if ( !consumable_buff )
      return;

    // Apply modifiers on the buff stats. Note, presumes that there's a single flask APL line in the profile or bad
    // things will happen, but that's a relatively good presumption.
    if ( auto buff = dynamic_cast<stat_buff_t*>( consumable_buff ) )
    {
      // BracketSim (21 Nov 2026, BS-01): Exacting Preparation, +20% to a flask's effect 1 (label 958).
      double mul = legacy_soulbind::exacting_preparation_multiplier( player, buff->data().id(), 1 );

      range::for_each( buff->stats, [ mul ]( stat_buff_t::buff_stat_t& s ) {
        s.amount *= mul;
      } );
    }
  }

  bool ready() override
  {
    if ( !player->consumables.flask )
      return false;

    if ( player->consumables.flask && player->consumables.flask->check() )
      return false;

    if ( player->consumables.battle_elixir && player->consumables.battle_elixir->check() )
      return false;

    if ( player->consumables.guardian_elixir && player->consumables.guardian_elixir->check() )
      return false;

    return dbc_consumable_base_t::ready();
  }
};

struct flask_t : public flask_base_t
{
  flask_t( player_t* p ) : flask_base_t( p, "flask" ) {}
};

struct oralius_whispering_crystal_t : public flask_base_t
{
  oralius_whispering_crystal_t( player_t* p, std::string_view options_str )
    : flask_base_t( p, "oralius_whispering_crystal", options_str )
  {}

  const spell_data_t* driver() const override
  {
    return player->find_spell( 176151 );
  }
};

struct crystal_of_insanity_t : public flask_base_t
{
  crystal_of_insanity_t( player_t* p, std::string_view options_str  )
    : flask_base_t( p, "crystal_of_insanity", options_str )
  {}

  const spell_data_t* driver() const override
  {
    return player->find_spell( 127230 );
  }
};

// ==========================================================================
// Potions (DBC-backed)
// ==========================================================================

struct potion_t : public dbc_consumable_base_t
{
  timespan_t pre_pot_time;
  bool dynamic_prepot;

  potion_t( player_t* p, util::string_view options_str )
    : dbc_consumable_base_t( p, "potion" ),
      pre_pot_time( 2_s ),
      dynamic_prepot( false )
  {
    add_option( opt_timespan( "pre_pot_time", pre_pot_time ) );
    add_option( opt_bool( "dynamic_prepot", dynamic_prepot ) );
    parse_options( options_str );

    type = ITEM_SUBCLASS_POTION;
    cooldown = player->get_cooldown( "potion" );

    // Note, potions pretty much have to be targeted to an enemy so expressions still work.
    target = p->target;
  }

  bool disabled_consumable() const override
  {
    return dbc_consumable_base_t::disabled_consumable() || !static_cast<bool>( sim->allow_potions );
  }

  std::string consumable_default() const override
  {
    if ( !player->potion_str.empty() )
    {
      return player->potion_str;
    }
    else if ( !player->default_potion().empty() )
    {
      return player->default_potion();
    }

    return {};
  }

  void initialize_consumable() override
  {
    dbc_consumable_base_t::initialize_consumable();

    // Setup a cooldown duration for the potion
    for ( const item_effect_t& effect : player->dbc->item_effects( item_data->id ) )
    {
      auto cd_grp = effect.cooldown_group;
      auto cd_dur = effect.cooldown_group_duration;

      // fallback to spell cooldown group & duration if item effect data doesn't contain it
      if ( cd_grp <= 0 && cd_dur <= 0 )
      {
        if ( auto spell = player->find_spell( effect.spell_id ); spell->ok() )
        {
          cd_grp = spell->_category;
          cd_dur = spell->_category_cooldown;
        }
      }

      if ( cd_grp > 0 && cd_dur > 0 )
      {
        cooldown->duration = timespan_t::from_millis( cd_dur );
        break;
      }
    }

    if ( cooldown->duration == 0_ms )
    {
      throw std::invalid_argument( "No cooldown found." );
    }

    // Sanity check pre-pot time at this time so that it's not longer than the duration of the buff
    if ( consumable_buff )
    {
      pre_pot_time = std::max( 0_ms, std::min( pre_pot_time, consumable_buff->data().duration() ) );
    }
  }

  void adjust_dynamic_prepot_time()
  {
    const auto& apl = player->precombat_action_list;

    auto it = range::find( apl, this );
    if ( it == apl.end() )
      return;

    pre_pot_time = 0_ms;

    std::for_each( it + 1, apl.end(), [ this ]( action_t* a ) {
      if ( a->action_ready() )
      {
        timespan_t delta =
            std::max( std::max( a->base_execute_time.value(), a->trigger_gcd ) * a->composite_haste(), a->min_gcd );
        sim->print_debug( "PRECOMBAT: {} pre-pot timing pushed by {} for {}", consumable_name, delta, a->name() );
        pre_pot_time += delta;

        return a->harmful;
      }
      return false;
    } );

    sim->print_debug( "PRECOMBAT: {} quaffed {}s before combat.", consumable_name, pre_pot_time );
  }

  void update_ready( timespan_t cd_duration = timespan_t::min() ) override
  {
    // dynamic pre-pot timing adjustment
    if ( dynamic_prepot && !player->in_combat )
      adjust_dynamic_prepot_time();

    // adjust for prepot
    if ( !player->in_combat )
      cd_duration = cooldown->duration - pre_pot_time;

    dbc_consumable_base_t::update_ready( cd_duration );
  }

  // Overwrite with fanciful execution due to prepotting
  void execute() override
  {
    action_t::execute();

    if ( consumable_action )
    {
      consumable_action->execute();
    }

    if ( consumable_buff )
    {
      timespan_t duration = consumable_buff->buff_duration();

      // BracketSim (7 Oct 2026, a player): Refined Palate (Venthyr, Theotar) - "The effects of combat potions last 100% to
      // 200% longer" (336243: effects 100 and 200). Rolled per potion, evenly between the two.
      if ( player->legacy_soulbinds.has( legacy_soulbind::REFINED_PALATE ) )
        duration *= 1.0 + rng().range( 1.0, 2.0 );

      if ( !player->in_combat )
      {
        duration -= pre_pot_time;
      }

      consumable_buff->trigger( duration );
    }
  }
};

// ==========================================================================
// Augmentation runes (Raiding consumable) (DBC-backed)
// ==========================================================================

struct augmentation_t : public dbc_consumable_base_t
{
  augmentation_t( player_t* p ) : dbc_consumable_base_t(p, "augmentation")
  {
    type = ITEM_SUBCLASS_CONSUMABLE_OTHER;
  }

  bool disabled_consumable() const override
  {
    return dbc_consumable_base_t::disabled_consumable() || !static_cast<bool>( sim->allow_augmentations );
  }

  std::string consumable_default() const override
  {
    if ( !player->rune_str.empty() )
    {
      return player->rune_str;
    }
    else if ( !player->default_rune().empty() )
    {
      return player->default_rune();
    }

    return {};
  }

  // Custom driver for now, we don't really want to include the item data for now
  const spell_data_t* driver() const override
  {
    if      ( util::str_in_str_ci( consumable_name, "defiled"        ) ) return player->find_spell( 224001 );
    else if ( util::str_in_str_ci( consumable_name, "focus"          ) ) return player->find_spell( 175457 );
    else if ( util::str_in_str_ci( consumable_name, "hyper"          ) ) return player->find_spell( 175456 );
    else if ( util::str_in_str_ci( consumable_name, "stout"          ) ) return player->find_spell( 175439 );
    else if ( util::str_in_str_ci( consumable_name, "battle_scarred" ) ) return player->find_spell( 270058 );
    else if ( util::str_in_str_ci( consumable_name, "veiled"         ) ) return player->find_spell( 347901 );
    else if ( util::str_in_str_ci( consumable_name, "draconic"       ) ) return player->find_spell( 393438 );
    // NOTE: still using hte old spell for Draconic Augment Rune in spelldata
    else if ( util::str_in_str_ci( consumable_name, "dreambound"     ) ) return player->find_spell( 393438 );
    else if ( util::str_in_str_ci( consumable_name, "crystallized"   ) ) return player->find_spell( 453250 );
    else if ( util::str_in_str_ci( consumable_name, "void_touched"   ) ) return player->find_spell( 1264426 );
    else return spell_data_t::not_found();
  }

  void init() override
  {
    dbc_consumable_base_t::init();

    if ( consumable_buff )
    {
      player->consumables.augmentation = consumable_buff;
    }
  }

  bool ready() override
  {
    if ( !player->consumables.augmentation )
      return false;

    if ( player->consumables.augmentation && player->consumables.augmentation->check() )
      return false;

    return action_t::ready();
  }
};

// ==========================================================================
// Food (DBC-backed)
// ==========================================================================

// Some foods (like Felmouth Frenzy) cannot be inferred from item data directly, so have a manual
// map to bind consumable names to driver spells.
static constexpr auto __manual_food_map = util::make_static_map<util::string_view, unsigned>( {
  { "seafood_magnifique_feast",  87545 },
  { "felmouth_frenzy",          188534 },
  { "lemon_herb_filet",         185736 },
  { "sugarcrusted_fish_feast",  185736 },
  { "fancy_darkmoon_feast",     185786 },
} );

struct food_t : public dbc_consumable_base_t
{
  food_t( player_t* p ) : dbc_consumable_base_t( p, "food" )
  {
    type = ITEM_SUBCLASS_FOOD;
  }

  bool disabled_consumable() const override
  {
    if ( player->race == RACE_EARTHEN_HORDE || player->race == RACE_EARTHEN_ALLIANCE )
      return true;

    return dbc_consumable_base_t::disabled_consumable() || !static_cast<bool>( sim->allow_food );
  }

  std::string consumable_default() const override
  {
    if ( !player->food_str.empty() )
    {
      return player->food_str;
    }
    else if ( !player->default_food().empty() )
    {
      return player->default_food();
    }

    return {};
  }

  void init() override
  {
    dbc_consumable_base_t::init();

    if ( consumable_buff )
    {
      player->consumables.food = consumable_buff;
    }
  }

  // For claritys sake, name the food buff with the food name. In HTML reports, it'll actually be
  // something like "Well Fed (buttered_sturgeon)".
  special_effect_t* create_special_effect() override
  {
    auto effect = dbc_consumable_base_t::create_special_effect();

    if ( item_data )
    {
      effect->name_str = util::tokenize_fn( item_data->name );
    }

    return effect;
  }

  // Generic food buffs need some special handling. Blizzard constructs food spell data such that
  // the primary spell applies the food/drink buffs, and starts a 10 second periodic effect for the
  // "Well Fed" buff. We find well fed buff here, and return it as the driver. This will in turn let
  // the special_effect_t automatically infer stats from that spell data.
  const spell_data_t* driver() const override
  {
    // First, check the manual map for food buffs that are not sourced from actual consumable food
    // (Felmouth Frenzy for example)
    auto it = __manual_food_map.find( consumable_name );
    if ( it != __manual_food_map.end() )
    {
      return player->find_spell( it->second );
    }

    // Figure out base food buff (the spell you cast from the food item)
    const spell_data_t* driver = dbc_consumable_base_t::driver();
    if ( driver->id() == 0 )
    {
      return driver;
    }

    // Check if the driver is directly registered as a special effect
    if ( auto db_item = unique_gear::find_special_effect_db_item( driver->id() ); db_item.size() )
    {
      return driver;
    }

    // Find the "Well Fed" buff from the base food
    for ( const spelleffect_data_t& effect : driver->effects() )
    {
      // Return the "Well Fed" effect of the food (might not always be named well fed)
      if ( effect.type() == E_APPLY_AURA && effect.subtype() == A_PERIODIC_TRIGGER_SPELL &&
           effect.period() == timespan_t::from_millis( 10000 ) )
      {
        return effect.trigger();
      }
    }

    return driver;
  }

  // Initialize the food buff, and if it's a stat buff, apply epicurean on it for Pandaren. On
  // action-based or non-stat-buff food, these must be applied manually. Note that even if the food
  // uses a custom initialization, if the resulting buff is a stat buff, modifiers will be
  // automatically applied.
  void initialize_consumable() override
  {
    // BracketSim (13 Nov 2026, a Level 60 player's suggestion; the author: it replaces buff food): food=born_anew is the Well
    // Fed a druid's Born Anew (any spec, a Finesse conduit, 258, spell 341280) gives on Rebirth - Well Fed 341449, +primary
    // stat for 1 hour. Midnight's data has neither spell, so the buff is built here. Value = the conduit's rank 13 (the
    // 9.2.7 ConduitRank table, legacy_conduits.hpp): the author checked it in game 13 Nov - an Enhanced item level 278 conduit
    // (rank 11 + 2) gave "Strength increased by 44" (278 -> 323 Strength on the sheet). Not doubled for Pandaren: it is
    // not a food.
    if ( util::str_compare_ci( consumable_name, "born_anew" ) )
    {
      double value = 44.0;
      std::size_t n = 0;
      const auto* rows = legacy_conduit::table( n );
      for ( std::size_t i = 0; i < n; ++i )
        if ( rows[ i ].id == 258 )
          value = rows[ i ].rank[ 12 ];

      id = 341449;
      name_str_reporting = "born_anew";
      auto buff = make_buff<stat_buff_t>( player, "well_fed_born_anew" );
      buff->add_stat( player->convert_hybrid_stat( STAT_STR_AGI_INT ), value );
      buff->set_duration( timespan_t::from_seconds( 3600 ) );
      buff->set_cooldown( 0_ms );
      consumable_buff = buff;
      return;
    }

    dbc_consumable_base_t::initialize_consumable();

    if ( !consumable_buff )
      return;

    // Apply modifiers on the buff stats. Note, presumes that there's a single food APL line in the profile or bad
    // things will happen, but that's a relatively good presumption.
    if ( auto buff = dynamic_cast<stat_buff_t*>( consumable_buff ) )
    {
      double mul = 1.0;

      if ( is_pandaren( player->race ) )
        mul *= 2.0;

      range::for_each( buff->stats, [ mul ]( stat_buff_t::buff_stat_t& s ) {
        s.amount *= mul;
      } );

      // BracketSim (21 Nov 2026, BS-01): Exacting Preparation raises Well Fed's EFFECT 1 by 20% (label 959) - the
      // first stat, and only when effect 1 is a stat (a two-stat food's second stat is not raised). Born Anew's Well
      // Fed (341449) carries no label: unchanged (the author 21 Nov: "Born anew is correct how it is already").
      double ep = legacy_soulbind::exacting_preparation_multiplier( player, buff->data().id(), 1 );
      auto sub  = buff->data().effectN( 1 ).subtype();
      if ( ep != 1.0 && !buff->stats.empty() && ( sub == A_MOD_STAT || sub == A_MOD_RATING ) )
        buff->stats.front().amount *= ep;
    }
  }

  bool ready() override
  {
    if ( !player->consumables.food )
      return false;

    if ( player->consumables.food && player->consumables.food->check() )
      return false;

    return dbc_consumable_base_t::ready();
  }
};

}  // END UNNAMED NAMESPACE

// ==========================================================================
// DBC-backed consumable base class
// ==========================================================================

dbc_consumable_base_t::dbc_consumable_base_t( player_t* p, std::string_view name_str )
  : action_t( ACTION_USE, name_str, p ),
    item_data( nullptr ),
    type( ITEM_SUBCLASS_CONSUMABLE ),
    consumable_action( nullptr ),
    consumable_buff( nullptr ),
    opt_disabled( false )
{
  add_option( opt_string( "name", consumable_name ) );
  add_option( opt_string( "type", consumable_name ) );

  harmful = callbacks = may_crit = may_miss = false;

  trigger_gcd = timespan_t::zero();

  // Consumables always target the owner
  target = player;
}

std::unique_ptr<expr_t> dbc_consumable_base_t::create_expression( std::string_view name )
{
  auto split = util::string_split<util::string_view>( name, "." );

  if ( split.size() == 2 && util::str_compare_ci( split[ 0 ], "consumable" ) )
  {
    if ( util::str_compare_ci( consumable_name, split[ 1 ] ) )
      return expr_t::create_constant( name, true );

    if ( consumable_name.size() < 2 )
      return expr_t::create_constant( name, false );

    auto last_char = std::prev( consumable_name.end() );
    if ( std::isdigit( *last_char ) && *std::prev( last_char ) == '_' )
    {
      std::string_view consumable_name_view = consumable_name;
      consumable_name_view.remove_suffix( 2 );

      if ( util::str_compare_ci( consumable_name_view, split[ 1 ] ) )
        return expr_t::create_constant( name, true );
    }

    return expr_t::create_constant( name, false );
  }

  return action_t::create_expression( name );
}

void dbc_consumable_base_t::execute()
{
  action_t::execute();

  if ( consumable_action )
  {
    consumable_action->execute();
  }

  if ( consumable_buff )
  {
    consumable_buff->trigger();
  }
}

void dbc_consumable_base_t::init()
{
  // Figure out the default consumable name if nothing is given in the name/type parameters
  if ( consumable_name.empty() )
  {
    consumable_name = consumable_default();
    // Check for disabled string in the consumable player scope option
    opt_disabled = util::str_compare_ci( consumable_name, "disabled" );
  }
  // If a specific name is given, we'll still need to parse the potentially user given "disabled"
  // option to disable the consumable type entirely.
  else
  {
    opt_disabled = util::str_compare_ci( consumable_default(), "disabled" );
  }

  if ( !disabled_consumable() )
  {
    item_data = find_consumable( *player->dbc, consumable_name, type );

    try
    {
      initialize_consumable();
    }
    catch ( const std::exception& )
    {
      std::throw_with_nested( sc_invalid_apl_argument(
        fmt::format( "Invalid consumable '{}' with expression '{}'.", consumable_name, signature_str ) ) );
    }
  }

  if ( auto con_data = dynamic_cast<consumable_buff_item_data_t*>( consumable_buff ) )
  {
    con_data->item_data = item_data;
  }

  action_t::init();
}

// Find a suitable DBC spell for the consumable. This method is overridable where needed (for
// example custom flasks)
const spell_data_t* dbc_consumable_base_t::driver() const
{
  if ( !item_data )
  {
    return spell_data_t::not_found();
  }

  for ( const item_effect_t& effect : player->dbc->item_effects( item_data->id ) )
  {
    // Note, bypasses level check from the spell itself, since it seems some consumable spells are
    // flagged higher level than the actual food they are in.
    auto ptr = dbc::find_spell( player, effect.spell_id );
    if ( ptr && ptr->id() == effect.spell_id )
    {
      return ptr;
    }
  }

  return spell_data_t::not_found();
}

  // Overridable method to customize the special effect that is used to drive the buff creation for
  // the consumable
special_effect_t* dbc_consumable_base_t::create_special_effect()
{
  auto effect = new special_effect_t( player );
  effect->type = SPECIAL_EFFECT_USE;
  effect->source = SPECIAL_EFFECT_SOURCE_ITEM;

  // BracketSim (30 Sep 2026): an old consumable whose spell "Scales with Casting Item's Level" (354) is valued at the
  // item level the game gives it, passed in bracketsim_consumable_ilvl (Elixir of the Mongoose: 12 in game, 23 in the
  // item data; read at the character's level it came out about double). No entry, no change.
  // BracketSim (2 Oct 2026): crafted consumables too. Flask of Tempered Aggression reads 21 Critical Strike on a level 80
  // in game (confirmed) and the engine gave 56 - the crafted path values it at the item data's level with no regard for
  // the character. An entry in bracketsim_consumable_ilvl now applies to a crafted item as well; no entry, no change.
  int game_ilvl = 0;
  if ( item_data && ( item_data->crafting_quality || driver()->flags( spell_attribute::SX_SCALE_ILEVEL ) ) )
  {
    for ( auto pair : util::string_split<std::string_view>( player->bracketsim.consumable_ilvl, "/" ) )
    {
      auto parts = util::string_split<std::string_view>( pair, ":" );
      if ( parts.size() == 2 && util::to_unsigned( parts[ 0 ] ) == item_data->id )
        game_ilvl = util::to_int( parts[ 1 ] );
    }
  }

  if ( item_data && ( item_data->crafting_quality || game_ilvl > 0 ) )
  {
    // Dragonflight consumables with crafting quality use the items ilevel for action/buff effect values, so if the
    // item_data has a crafting quality, create an item for the effect to use
    consumable_item = std::make_unique<item_t>( player, "" );
    consumable_item->parsed.data.name = item_data->name;
    consumable_item->parsed.data.id = item_data->id;
    consumable_item->parsed.data.level = game_ilvl > 0 ? game_ilvl : item_data->level;
    consumable_item->parsed.data.inventory_type = INVTYPE_TRINKET;  // DF consumables use trinket CR multipliers
    consumable_item->parsed.data.crafting_quality = item_data->crafting_quality;

    effect->item = consumable_item.get();
  }

  return effect;
}

  // Attempts to initialize the consumable. Jumps through quite a few hoops to manage to create
  // special effects only once, if the user input contains multiple consumable lines (as is possible
  // with potions for example).
void dbc_consumable_base_t::initialize_consumable()
{
  if ( driver()->id() == 0 )
  {
    throw std::invalid_argument( "Unable to find consumable." );
  }

  // populate ID and spell data for better reporting
  id = driver()->id();
  s_data_reporting = driver();
  name_str_reporting = s_data_reporting->name_cstr();
  util::tokenize( name_str_reporting );

  auto effect = unique_gear::find_special_effect( player, driver()->id(), SPECIAL_EFFECT_USE );
  // No special effect for this consumable found, so create one
  if ( !effect )
  {
    effect = create_special_effect();
    unique_gear::initialize_special_effect( *effect, driver()->id() );

    // First special effect initialization phase could not deduce a proper consumable to create
    if ( effect->type == SPECIAL_EFFECT_NONE )
    {
      throw std::invalid_argument(
        "First special effect initialization phase could not deduce a proper consumable to create." );
    }

    // Note, this needs to be added before initializing the (potentially) custom special effect,
    // since find_special_effect for this same driver needs to find this newly created special
    // effect, not anything the custom init might create.
    player->special_effects.push_back( effect );

    // Finally, initialize the special effect. If it's a plain old stat buff this does nothing,
    // but some consumables require custom initialization.
    unique_gear::initialize_special_effect_2( effect );
  }

  // And then, grab the action and buff from the special effect, if they are enabled
  // Cooldowns are handled via potion_t::cooldown so we 0 out any on the action/buff
  consumable_action = effect->create_action();
  if ( consumable_action )
  {
    consumable_action->cooldown->duration = 0_ms;
  }

  consumable_buff = effect->create_buff();
  if ( consumable_buff )
  {
    consumable_buff->set_cooldown( 0_ms );
    consumable_buff->s_data_reporting = s_data_reporting;
  }
}

bool dbc_consumable_base_t::ready()
{
  if ( disabled_consumable() )
  {
    return false;
  }

  return action_t::ready();
}

// ==========================================================================
// consumable_t::create_action
// ==========================================================================
namespace consumable
{
action_t* create_action( player_t* p, std::string_view name, std::string_view options_str )
{
  if ( name == "flask" || name == "phial" )
  {
    p->sim->error( "Flask Action has been depreciated and is no longer needed in the Precombat APL\n" );
    // Since the buff was already triggered early in player_t::arise(), its safe to return the action here
    // as flask_t::ready() checks if the buff is already active. This prevents the sim from erroring out
    // due to failing to "create" the action.
    return p->consumables.flask_action;
  }
  if ( name == "food" )
  {
    p->sim->error( "Food Action has been depreciated and is no longer needed in the Precombat APL\n" );
    // Since the buff was already triggered early in player_t::arise(), its safe to return the action here
    // as food_t::ready() checks if the buff is already active. This prevents the sim from erroring out
    // due to failing to "create" the action.
    return p->consumables.food_action;
  }
  if ( name == "augmentation" )
  {
    p->sim->error( "Augmentation Rune Action has been depreciated and is no longer needed in the Precombat APL\n" );
    // Since the buff was already triggered early in player_t::arise(), its safe to return the action here
    // as augmentation_t::ready() checks if the buff is already active. This prevents the sim from erroring out
    // due to failing to "create" the action.
    return p->consumables.augmentation_action;
  }

  if ( name == "potion" )
    return new potion_t( p, options_str );
  if ( name == "elixir" )
  {
    // An APL line that names an elixir keeps working; one without options is
    // the pre-created action the elixir= option drives, the same shape flasks
    // and food use.
    if ( !options_str.empty() )
      return new elixir_t( p, options_str );
    return p->consumables.elixir_action;
  }
  if ( name == "health_stone" )
    return new health_stone_t( p, options_str );
  if ( name == "mana_potion" )
    return new mana_potion_t( p, options_str );

  // Misc consumables
  if ( name == "oralius_whispering_crystal" )
    return new oralius_whispering_crystal_t( p, options_str );
  if ( name == "crystal_of_insanity" )
    return new crystal_of_insanity_t( p, options_str );

  return nullptr;
}

void create_consumeable_actions( player_t* p )
{
  // Create consumable actions for effects without APL actions
  p->consumables.food_action = new food_t( p );
  p->consumables.flask_action = new flask_t( p );
  p->consumables.augmentation_action = new augmentation_t( p );
  p->consumables.elixir_action = new elixir_t( p );
  p->consumables.elixir2_action = new elixir_t( p, "", 1 );
}

void elixirs_on_arise( player_t* p )
{
  // A flask fills both elixir slots, so it keeps out the battle elixir, the guardian elixir and Gift of Arthas.
  bool flask_up = p->consumables.flask && p->consumables.flask->check();
  p->gift_of_arthas_active = p->gift_of_arthas && !flask_up;
  if ( flask_up )
    return;
  for ( auto a : { p->consumables.elixir_action, p->consumables.elixir2_action } )
    if ( auto e = dynamic_cast<elixir_base_t*>( a ); e && e->usable )
      e->execute();
}
}  // namespace consumable
