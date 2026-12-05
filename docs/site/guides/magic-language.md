# Build file-defined magic languages

The magic language frontend turns file-defined vocabulary and grammar into typed
spell programs. `Language::Casting` prepares a finite, immutable casting plan;
`Execution::Runtime` runs it through game-implemented capabilities. The game
owns its characters, objects, collision, resources and gameplay rules. No
magic-owned `Actor`, actor base class or whole-actor snapshot is required by
this path.

The English, French and German starter packages in
`projects/magic/content/languages/` provide playable, finite constructions. The
synthetic grammars in `projects/magic/content/frontend/` remain small schema
examples and regression fixtures.

## Try the spellcraft sandbox

Build the interactive consumer in an existing magic-enabled build and start it
with the language data directory:

```sh
cmake --build build/magic-system-verify --target magic_spellcraft
build/magic-system-verify/projects/magic/magic_spellcraft projects/magic/content/languages
```

The session starts in English with no learned language knowledge. Marker A names
`amber`, B names `birch`, and an aim point is already selected. Teach the ordinary
English constructions explicitly, enter a spell, then preview and cast it:

```text
spell> :lesson en.basic
spell> deal 8 fire damage to target A
spell> :preview
spell> :cast
spell> :status
```

Entering text shows its literal effects, recipients, quantities and source byte
ranges. It never casts or teaches the caster. Preview reports the demo game's
actual costs and staged outcomes while preserving its state. Cast repeats
analysis and admission using the current selections and knowledge; a previous
preview reserves neither resources nor recipients. The game owns its wounds,
energy, mitigation, stacking and collision in private application storage. That
small demo model is not an SDK character class or a required game schema.

Use `:lessons` and `:knowledge` to inspect learning. Ordinary and compact forms
have different prerequisites; for example, `:lesson en.compact` teaches the
English compact register. Lessons add knowledge only for this session. Select a
different standalone pack with `:profile fr` or `:profile de`. Use
`:select A birch`, `:select B amber` or `:select A none` to change displayed
markers. Only used markers must resolve, A and B must be distinct when both are
used, and self expressions retain the genuine caster. `:aim x y z` selects an
integer-millimetre point; `:aim none` removes it. `:help` lists the commands.

Authored examples let you compare expression effort without guessing another
language's grammar. Detailed examples, selection and comparison show an authored
English gloss and an explanation of the construction's word order, omissions and
scope. Compact examples are identified as learned casting registers. The literal
effect display remains the execution authority; English help changes no meaning
or knowledge:

```text
spell> :examples
spell> :examples shield.flight.shared
spell> :use shield.flight.shared 1
spell> :compare shield.flight.shared
```

`:use` selects the indicated example's pack or composition and its phrase; the
variant index starts at one. It grants no knowledge. `:compare` reports word
count, normalized meaning equivalence and missing knowledge for the authored
alternatives. It changes neither the current expression nor the game. For the
mixed-school example, explicitly choose the relevant lessons or the demo's
broad `:lesson all`, then use:

```text
spell> :module en.with.fr.de.effects
spell> 3 s schild 8 und flug then soins 4 pour chaque cible
spell> :compare mixed.school.conventions
```

The console discovers standalone pack aliases and composition IDs from
`modules.json`; `:profile` and `:modules` list them. The
[spellcraft guide](../../../projects/magic/content/languages/spellcraft-guide.json)
supplies editable `lessons`, construction `notes` and comparison `examples`.
The [English teaching source](../../../projects/magic/content/languages/spellcraft-teaching.json)
holds each variant's `gloss` and `explanation`; `generate-spellcraft-guide.py`
joins these to exact pack/module/phrase identities and refuses stale or missing
rows. Edit the teaching source and regenerate the guide when changing supplied
examples. Consumers load the generated guide; they do not translate at runtime.
Notes explain authored defaults such as omitted A, a shared duration and fixed
projectile settings. Examples are finite supplied expressions, not automatically
generated paraphrases. Changing vocabulary or meaning still belongs in the
grammar, meanings, units or game rules that own it.

Ordinary German verb phrases retain their local accusative or dative recipient
forms. The neutral recipient slot remains available to compact constructions and
typed imports. Full French sphere descriptions provide the material's article or
elision, including `d'arcanes`, and explicitly refer back to the sphere when
describing its explosion. These finite forms support the supplied game commands;
they do not provide general morphology or number-agreement validation.

Projectile preview covers release admission. It cannot promise a later hit or
its recipients. To observe a projectile's actual contact in this small scene:

```text
spell> :profile en
spell> :lesson en.compact
spell> bolt 20 m cold 8 and chill 3 s
spell> :preview
spell> :cast
spell> :advance 6
```

The demo game advances its straight flight, establishes contact and submits that
contact to the capability runtime. A condition's expiry starts at impact time.
An area projectile can contact represented terrain; an actor-hit projectile
blocked by that terrain ends without applying its payload. Misses, range limits
and endpoints also retire flights without payload. `:advance ticks` advances
relative to the current tick; it also expires due grants. Use `:cancel serial`
with a committed cast's printed source serial to remove its remaining grants
and flights. Cancellation preserves damage, healing and spent energy. `:quit`
or EOF cancels retained sources before closing the session. `--no-prompt`
suppresses prompts for scripted input.

Language failures distinguish incomplete syntax, ambiguous or unsupported
meaning, missing knowledge, missing selections and missing aim. A game refusal
is separate. For example, after preparing a learned damage expression,
`:support damage off` makes preview or cast report an unsupported capability;
`:support damage on` restores it. The five toggleable operation IDs are
`damage`, `restore`, `absorption`, `grant_movement` and `apply_condition`.
Game-owned quantity or resource limits instead report a game refusal.

## Use the starter languages

The packages share damage, healing, absorption shields, temporary flight and
registered timed conditions. A reusable effect bundle can apply directly to
selected recipients, to a projectile's struck actor, or to actors around its
physical impact point. They construct effects rather than selecting named spell
recipes. All three languages support explicit independently targeted ordered
clauses, with up to four admitted core effects. The same spell can have a longer
ordinary command and a shorter learned casting convention; each package makes
some constructions particularly convenient:

| Package | Affordance | Example |
| --- | --- | --- |
| English/Common | Flexible explicit subjects and direct commands. | `burn target A for 8 points then heal me for 3 points` |
| French/Concord | One stated support strength applies to each of two selected recipients. | `rends 8 points de vie à chacune des deux cibles` |
| German/Measure | Compact commands default to A; one duration can scope shield and flight. | `für 3 sekunden schild 8 und flug` |

These are authored game rules, not claims about the real languages. A French
paired heal of eight gives eight to A and eight to B, priced as two effects. The
German example grants an eight-point absorption shield and flight to A for three
seconds each. It grants the ability to fly; ordinary movement still moves the
recipient and respects their body rules. The shared duration does not make the
effects maintained or refund consequences when they expire.

Have the game display markers **A** and **B** on selected actors. Bind A to the
source role `target` and B to `partner`, using full game entity identities.
Markers name distinct actors; repeated use of A can still affect A several
times. `me`, `myself`, French self forms and German `mich`/`mir` mean the
genuine caster. Missing required selections refuse. A self-only expression
requires no selection, and unused selections do not become external program
inputs. The packages do not look up arbitrary visual descriptions or guess an
actor from an ambiguous name.

A few complete single-effect forms:

| English | French | German |
| --- | --- | --- |
| `deal 8 fire damage to target A` | `inflige 8 dégâts de feu à la cible A` | `füge ziel A 8 feuerschaden zu` |
| `restore 8 health to B` | `rends 8 points de vie à la cible B` | `heile das ziel B um 8 lebenspunkte` |
| `shield myself with 8 points for 5 seconds` | `protège-moi avec un bouclier de 8 points pendant 5 secondes` | `schütze mich mit einem schild von 8 punkten für 5 sekunden` |
| `let A fly for 5 seconds` | `fais voler A pendant 5 secondes` | `lass das ziel für 5 sekunden fliegen` |

French also supports paired shields, paired flight and a four-effect heal/shield
construction. German supports focused `dann` clauses and a full form of its
compound: `gib dem ziel für 5 sekunden einen schild von 8 punkten und die
fähigkeit zu fliegen`. The authored [case
corpus](../../../projects/magic/content/languages/cases.json) contains
additional supported phrases and deliberate refusals.

Grammar quantities are positive integers, strength 1–1000 and duration 1–60
seconds; distance magnitudes are 1–1000 in an explicitly stated distance unit.
The selected game rules can impose tighter caster caps. The sample units define
one second as 100 ticks. The optional reference simulator uses a six-second
default turn; `Execution::Runtime` imposes no turn or action economy. All three
packs use whitespace tokenization and ASCII case folding. Accents and umlauts
retain their authored UTF-8 spelling. Number words, decimals, arbitrary
punctuation and free-form descriptive targeting are outside these starter
grammars. Mixing requires an explicitly selected composition manifest.

## Express one spell in different languages

The [equivalence
corpus](../../../projects/magic/content/languages/equivalence.json) defines
thirteen semantic examples with explicit, compact and mixed expressions. For an
eight-point shield on A lasting three seconds:

| Language | Ordinary command | Learned casting register |
| --- | --- | --- |
| English | `shield A with 8 points for 3 seconds` | `shield A 8 3 s` |
| French | `protège A avec un bouclier de 8 points pendant 3 secondes` | `bouclier A 8 3 s` |
| German | `schütze das ziel A mit einem schild von 8 punkten für 3 sekunden` | `schild 8 3 s` |

The German positional form declares capacity first, duration second, and the
omitted subject as displayed A. This is a construction-local convention. It does
not change the meaning of an omitted subject in an imported French construction.
A missing selection refuses. The ordinary forms remain available without
learning the compact convention. Full commands and shortcuts describe the same
effects. The supplied reference rules use the same powers, caps and pricing for
both; fewer words do not reduce the reference mana price. A game implements its
own admission policy through the capability boundary described below.

The elemental, restoration, warding and kinetic schools are content concepts in
`productions[].concepts`. Compact effect constructions additionally require a
`convention.<school>.<locale>.compact` concept. For example, the short German
shield requires `school.warding` and `convention.warding.de.compact`; its full
ordinary command does not require that compact convention. The [school
manifest](../../../projects/magic/content/languages/schools.json) explains these
authored choices for help and authoring. It does not grant abilities or replace
the production knowledge checks.

The projectile example explicitly states strength, travel distance and blast
radius. These ordinary and compact forms describe the same spell:

```text
send a sphere of fire with strength 8 toward aim for 20 meters and explode on first contact with anything in a radius of 20 feet
feuer kugel 8 20 m kontakt explosion 20 fuß
```

The game supplies a trusted `aim` point. The authored projectile preset is a
100-mm-radius straight projectile moving 1000 mm per tick, checked every tick,
with at most one contact and a 100-tick lifetime. The game supplies collision
notifications from its represented world. In the optional reference simulator,
physical contact includes an actor, solid object, solid cell or obstructing
field; an unrepresented floor is not inferred. On contact this spell deals eight
fire damage to up to 64 actors in a sphere centered at the actual impact point.
The blast can hit the caster. Travel is 20,000 mm; twenty feet gives a 6096-mm
blast radius. A one-foot radius would require 304.8 mm and refuses exact
integer-mm conversion. Missing strength, travel or blast radius is not guessed.
This older damage-only construction remains supported alongside the reusable
bundles below. Straight projectiles with one contact are currently supported;
the language adapter does not expose arbitrary trigger programs.

## Reuse one effect bundle with different deliveries

The following commands reuse eight cold damage followed by a three-second
`condition.chilled` contribution. The operation and condition IDs come from the
selected game registry. The sample reference rules give this condition a
half-speed modifier; the game capability implements its actual movement and
stacking policy.

| Delivery | English casting register | Recipient rule |
| --- | --- | --- |
| Direct | `cold A 8 then chill A 3 s` | Both effects address selected A. |
| Struck actor | `bolt 20 m cold 8 and chill 3 s` | Both effects address the actor actually struck. |
| Impact area | `orb 20 m blast 20 ft cold 8 and chill 3 s` | Select one actor set around the actual contact point, then apply both effects to it. |

The payload admits one through four ordered effects, each with its own quantity
and duration. For example, `bolt 20 m heal 3 and flight 2 s` delivers
restoration and flight instead of damage. `bolzen 20 m kälte 4 und verlangsamung
2 s und schild 5 3 s und flug 4 s` combines cold damage, a condition, a shield
and flight with independent durations. The wrapper supplies range and, for an
area, one shared radius and recipient selector. It does not silently add damage
to a healing projectile.

For the cold/condition actor-hit spell, these forms have the same meaning:

```text
launch a projectile toward aim for 20 meters carrying 8 cold damage and chill for 3 seconds on actor impact
trait 20 m froid 8 et lenteur 3 s
bolzen 20 m kälte 8 und verlangsamung 3 s
```

All three languages also supply explicit and compact area forms. Actor-hit
programs use native `eligible_entity` contact and the role `projectile.target`;
terrain supplies no actor recipient. Area programs use `physical_first` contact
and `projectile.position` as their sphere center, so terrain contact can trigger
an area without inventing an actor for the terrain. These presets include the
caster in a blast when the caster lies inside it. A flight that expires, is
canceled or reaches its endpoint without contact applies no payload.

The [capability expression
corpus](../../../projects/magic/content/languages/capability-equivalence.json)
keeps equivalent language forms grouped **within a delivery**. A direct spell, a
future actor hit and a future area hit have different recipients or timing;
`Casting::equivalent` must not treat those deliveries as the same spell. It
compares ordered literal effects, logical recipients, delivery geometry and rule
definitions. It does not establish game authorization, equal configured prices
or successful future collisions.

## Compose typed language parts

Each starter pack exports `subject`, `health.amount`, `duration`, `distance`,
`element`, `condition`, `effect`, `effects`, `spell`, `payload.hit` and
`payload.area`. These names are typed contracts: selectors, dimensioned numbers,
identities, expressions or expression lists. `payload.hit` and `payload.area`
both carry expressions, but their distinct port names preserve recipient
context. A pack's imports have the same port names and a local fallback such as
`duration.local`. Standalone interpretation uses those local definitions.

Load each pack with `Frontend::load_pack` and supply immutable handles as
`Frontend::Module` entries to `Frontend::compose_pack`. The application chooses
an explicit schema-1 manifest containing only `schema`, `id`, `revision`,
`start` and `bindings`. For example, the provided [French-duration
composition](../../../projects/magic/content/languages/modules/en.with.fr.duration.json)
selects the English spell export and supplies its duration slot from French:

```json
{
  "schema": 1,
  "id": "en.with.fr.duration",
  "revision": 1,
  "start": {"module": "en", "export": "spell"},
  "bindings": [{
    "module": "en", "slot": "duration",
    "providers": [{"module": "fr", "export": "duration"}]
  }]
}
```

This composition understands `shield A with 8 points pendant 3 secondes`.
Standalone English refuses that foreign duration. The provider remains a
complete typed construction, with its own source evidence, knowledge
requirements and local defaults. This is not a merged dictionary or a guessed
language switch. Port name, kind and dimension must match; incompatible imports
refuse composition. Explicit provider lists can offer a finite union, for
example English or French whole effects joined by an English `then`. The [module
index](../../../projects/magic/content/languages/modules.json) is help and
authoring data; load its individual `modules/*.json` files as composition
manifests.

The one-shot `magic_spell` consumer's `mixed` language selects the whole-effect
composition
`modules/en.with.fr.de.effects.json` by default. English `then` can join
complete English, French or German effects, while each provider keeps its own
subject, quantity and duration conventions. For example:

```text
für 3 sekunden schild 8 und flug then soins 4 pv pour chaque cible
```

This gives A an eight-point shield and flight, each lasting three seconds, then
restores four points to A and four to B. It combines German's shared-duration
warding/kinetic construction and French's paired restoration construction. Those
are four ordinary effects, with the same price and consequences as four explicit
clauses. The actor needs all imported compact school conventions and the English
joining construction. No school capability is exclusive to a language.

A more compact learned register is `3 s schild 8 und flug then soins 4 pour
chaque cible`. The typed slots explicitly fix the bare capacity/healing amounts
to health points, the positional `3 s` duration scopes shield and flight, and
German's omitted subject means displayed A. In the supplied equivalent examples:

| Expression | Whitespace words |
| --- | ---: |
| English explicit four effects | 27 |
| French explicit four effects | 34 |
| German explicit four effects | 38 |
| English compact four effects | 18 |
| French compact four effects | 16 |
| German compact four effects | 13 |
| Mixed readable shared/paired form | 14 |
| Mixed positional shared/paired form | 12 |

These compare this finite corpus, not every possible paraphrase in a real
language. The complete-effect union does not automatically permit a French unit
phrase or element inside an English effect. Use the selected `--module` fragment
manifests above for embedded constructions. This keeps the allowed alternatives
finite; merging every provider into every slot can exhaust a legitimate parser
candidate budget rather than make a useful casting language.

Payloads can be imported independently of their delivery wrapper. For example:

| Manifest | Expression | Composition |
| --- | --- | --- |
| `modules/en.with.fr.hit.payload.json` | `bolt 20 m froid 8 et lenteur 3 s` | English delivery with a complete French actor-hit payload. |
| `modules/en.with.de.area.payload.json` | `orb 20 m blast 20 ft kälte 8 und verlangsamung 3 s` | English area delivery with a complete German area payload. |
| `modules/en.with.fr.de.delivery.parts.json` | `bolt 20 m froid 8 et lenteur für 3 sekunden` | English delivery, French payload and German duration inside that payload. |

The actor must know the actual imported constructions and school conventions.
Knowing English delivery does not confer French payload knowledge. An actor-hit
payload cannot be wired into the area port just because both values have
`Expression` type: composition checks the port name as well as its type.

The area meaning uses ordinary spellcode to bind its parsed radius before the
projectile: a native `Sequence` contains a literal Distance `BindNumber`
exporting `cast.blast_radius`, followed by the projectile. Each area payload
atom refers to that number for `region_radius` and to `projectile.position` for
`region_center`. The native compiler validates this scope before casting
adaptation. The finite adapter accepts this exact literal-only prelude, records
the literal radius in the immutable description, and emits canonical admission
queries. It does not interpret arbitrary number-binding programs or patch
unknown target placeholders. Hit and area meanings are generated from the same
effect templates, so changing the delivery preserves payload definitions while
giving them the correct typed recipient context.

For the one-shot reference consumer:

```sh
build/magic-system-verify/projects/magic/magic_spell projects/magic/content/languages en "shield A with 8 points pendant 3 secondes" --module=modules/en.with.fr.duration.json --inspect
```

`--inspect` reports native effect/delivery quantities and word count. The
optional `--module` selects composition and the sample mixed casting profile.
Regular CLI output reports the quote and actual immediate demo outcome.
Projectile contact runs after release in the engine lifecycle; descriptor
equality alone does not prove contact outcomes. The maintained [corpus
runner](../../../projects/magic/tools/verify-language-equivalence.py) compares
all thirteen groups through both consumer modes, checks declared semantic
values, equal costs and immediate outcomes, shorter stated conventions and
specified refusals. Whitespace word count measures this authored text; it is not
a universal measure of language difficulty.

Edit the JSON packages directly for runtime use. The optional
`projects/magic/tools/generate-language-packages.py` authoring tool regenerates
the sample packs, shared meanings/units, school help, manifests and corpus from
small constructors. It does not run when the engine loads language data. Keep
the meanings mechanical, put vocabulary and grammatical choices in packs, and
keep unit conversion in the selected unit profile. A projectile range and blast
radius both have Distance type but remain distinct named semantic arguments.

## Add SDK feedback to a game

Link `Cheryl::Magic` and include `<magic/spellcraft.h>` for pure language
feedback. `Spellcraft::analyze` reuses casting preparation and the execution
owner's request normalization. It invokes no game callback and grants no
knowledge. The application supplies its loaded casting profile, authenticated
caster, current selections, optional aim and persisted knowledge.

This fragment assumes those inputs, an existing capability `runtime`, and
application-loaded UTF-8 strings `guide_json` and `player_text`:

```cpp
#include <magic/spellcraft.h>
#include <stdexcept>

namespace SF = Magic::Spellcraft;

auto guide = SF::load_guide(guide_json);
if (!guide)
    throw std::runtime_error(guide.error().message);

SF::Context context{profile, caster, {{"target", a}}, current_aim};
auto analysis = SF::analyze(player_text, context, actor_knowledge, {}, &*guide);
if (!analysis)
    throw std::runtime_error(analysis.error().message);

// The UI displays preparation.expression, issues, missing and notices first.
if (analysis->ready()) {
    auto preview = runtime->preview(*analysis->request, actor_knowledge);
    // Display the receipt or classify its Execution::Problem for the player.
}
```

`Analysis::preparation.expression` retains exact literal effects and delivery.
Structured `issues` distinguish syntax, incomplete input, ambiguity, unsupported
meaning, missing knowledge, invalid or missing selections, and missing aim.
They retain grammar expectations and original UTF-8 byte spans; malformed data,
encoding or exhausted limits return a `Language::Problem` instead of a partial
analysis. `derivation` selects one complete original learning path, and `missing`
contains the smallest missing set for that path, including the selected casting
profile. It never combines alternative derivations into a larger obligation.
Construction `notices` come only from evidence on that selected path.

A normalized `request` remains inspectable when knowledge is missing, while
`ready()` requires no local issues. Readiness grants no live game permission.
On an explicit cast action, repeat analysis with current input, selections and
knowledge, then call `Runtime::invoke` with the fresh request and current
knowledge. Both `preview` and `invoke` recheck runtime authority and game
admission. `Spellcraft::classify_game_problem` separates unsupported capabilities
from game-owned refusals and other execution failures. A projectile preview
reports release policy and costs; later game contact determines its outcomes.

`Spellcraft::load_guide` validates bounded schema-1 metadata containing
`schema`, `id`, `revision`, `notes`, `lessons` and `examples`. Notes associate an
original evidence ID with a presentation code and message. Lessons list explicit
knowledge requirements; examples list authored pack/module/phrase variants.
Variants may also contain nonempty UTF-8 `gloss` (up to 512 bytes) and
`explanation` (up to 1024 bytes) presentation fields. Existing guides may omit
either field. The loader preserves this text without interpreting it as grammar,
learning requirements or spell effects.
Loading or analyzing this metadata never teaches a lesson, changes grammar or
fills missing spell quantities. The console is one consumer; a game can present
the same analysis through its own UI and its own progression rules.

## Connect wording to game admission

Link `Cheryl::Magic` and include `<magic/execution.h>`. It includes the
world-free `<magic/language-casting.h>` preparation API. Load shared meanings,
units and the selected grammar or composition; load its `en-profile.json`,
`fr-profile.json`, `de-profile.json` or `mixed-profile.json` against the exact
registry retained by your game port. Immutable handles pin content. A locale
string or reused package ID alone grants neither knowledge nor casting
authority.

The game implements `Execution::GamePort::begin()` and returns a
`GameTransaction`. That transaction offers the pure virtual capabilities the
game supports: `Damage`, `Restoration`, `Protection`, `Movement`, `Conditions`,
`Spatial` and `Projectiles`. An unsupported capability stays absent and refuses
before cast admission. Characters need no magic base class; the game adapter may
use its own classes, components or other storage.

This invocation fragment assumes application-owned UTF-8 strings
`meanings_json`, `units_json`, `pack_json` and `profile_json`; a
`std::shared_ptr<E::GamePort> game` implemented by the application; and the
invoking player's persisted `actor_knowledge`. The selected identities are
`E::Entity` values issued by that game. The example values are those used by the
maintained fixture, not identities created or authenticated by the magic
runtime:

```cpp
#include <magic/execution.h>
#include <expected>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace C = Magic::Language::Casting;
namespace E = Magic::Execution;
namespace F = Magic::Language::Frontend;

// Insert in the application's setup/cast function with the inputs described above.
auto require = []<class T, class P>(std::expected<T, P> result) -> T {
    if (!result)
        throw std::runtime_error(result.error().message);
    if constexpr (!std::is_void_v<T>)
        return std::move(*result);
};
auto meanings = require(F::load_meanings(meanings_json));
auto units = require(F::load_units(units_json));
auto pack = require(F::load_pack(pack_json, meanings));
auto profile = require(C::load_profile(profile_json, pack, units, game->registry()));
auto prepared = require(C::prepare("deal 8 cold damage to A then chill A for 3 seconds", profile));
auto expression = prepared.accepted();
if (!expression)
    throw std::runtime_error("Inspect status, interpretation and diagnostic.");

auto runtime = require(E::Runtime::create(game));
const E::Entity caster{57, 1, 9};
const E::Entity a{57, 2, 9};
E::CastRequest request{expression, caster, {{"target", a}}, {}};
auto receipt = require(runtime->invoke(request, actor_knowledge));
// This game applies its cold-damage policy and installs its own condition grant.
require(runtime->advance_to(300)); // Three seconds after a cast at tick zero.
```

`Entity` contains a game domain, key and generation. The game validates live
existence, type and permissions; the runtime never treats a key as an actor
storage index. The runtime checks complete identities, used marker bindings,
selected language knowledge and the pinned registry before asking the game to
admit the cast. `Casting::validate_knowledge` requires one complete derivation
including the selected profile's knowledge ID. Never grant whatever knowledge an
utterance happens to request. The one-shot `magic_spell` CLI deliberately creates
a fully trained reference actor for demonstration; `magic_spellcraft` starts
with empty knowledge and explicit lesson commands.

`GameTransaction::admit` receives the complete frozen expression, the caller's
game-authenticated caster and normalized used bindings. The game owns live
ability permission, quantity limits, target eligibility, resource prices and
action policy. The runtime does not automatically import the reference model's
mana, turns, hit points or action budgets. Capability callbacks implement actual
effects under those rules. `EffectContext` supplies source, caster, recipient,
tick, operation and a selector borrowed for that callback; payloads supply typed
quantities and registered identities. The game may apply mitigation, refuse an
invalid target, or return an unapplied outcome under its own policy.

For example, insert these overrides in a game transaction that also implements
`E::Damage`. Here `combat` is an existing game-owned service operating on that
transaction's staged state; it validates the selector and identity, then applies
the game's own damage rules:

```cpp
E::Damage* damage() noexcept override { return this; }
E::Result<E::Outcome> apply_damage(
    const E::EffectContext& context,
    const Magic::Semantics::Damage& damage
) override {
    return combat.apply_damage(context.target, damage.type, damage.amount,
                               context.caster, context.selector);
}
```

The application still implements `supports`, `admit` and `prepare` for that
transaction and `registry`/`begin` for its port. The maintained [capability
consumer](../../../projects/magic/tests/execution.cpp) shows that full scaffold
using game-owned wounds, energy, stride and grant storage. It does not create
`World::Actor` or `ActorSpec` values. Its deliberately game-specific price, cold
mitigation and condition stacking illustrate the ownership boundary rather than
a required game character schema.

### Publish, expire and cancel

One game transaction covers admission, every ordered effect, grant installation
and projectile launch. Earlier staged effects are visible to later callbacks.
Capabilities and their pointers remain stable throughout that transaction.
`prepare()` completes validation and allocation, then obtains exclusion from
conflicting game publication. Its `PreparedCommit::commit() noexcept` publishes
all staged game changes without failure; destruction before commit aborts them.
The runtime publishes its own lifetime changes with the same accepted operation.
Callbacks must not reenter the runtime, and callers serialize runtime access.
Failures or allocation exceptions before publication preserve both owners.

`preview` runs the same staged operation and preparation, then aborts
publication. It returns observed costs and outcomes, with no usable source,
grant or projectile identities. It reserves no resources. A later invocation
performs fresh game admission. There is one admission for a projectile launch;
its impact does not charge a second casting price.

For shields, movement and conditions, the game returns opaque grant tokens. The
runtime tracks only source, recipient, token and expiry. `advance_to(tick)`
revokes due grants at their deadlines; `cancel(source)` removes only that
source's grants and pending projectiles. Removal callbacks must safely ignore
already consumed shields and retired entities. A complete committed game token
is never reused. Expiration removes a contribution; it does not refund damage,
healing or spent resources, nor restore a saved whole-character snapshot.

The application advances the runtime's monotonic tick clock alongside its game.
A condition delivered at tick 50 for 300 ticks expires at tick 350. Advancing
the magic clock does not regenerate the game's actions or simulate its movement.
Retain source IDs from committed receipts and cancel active sources before
destroying a runtime if the game will continue running. The destructor does not
silently call game removal interfaces.

### Deliver projectiles through game collision

Set `CastRequest::aim` to the trusted game-selected point when preparing a
projectile request. `Projectiles::launch` receives the frozen delivery, source,
expression, aim and launch tick. The game owns projectile movement, collision,
range and endpoint handling. The runtime retains the opaque projectile token and
its finite lifetime, not a duplicate physics actor.

Using the profile, runtime and game identities above, invoke an area expression
with the player's persisted knowledge of its required constructions:

```cpp
auto area_preparation = require(C::prepare("orb 20 m blast 20 ft cold 8 and chill 3 s", profile));
auto area_expression = area_preparation.accepted();
if (!area_expression)
    throw std::runtime_error("Inspect the area expression diagnostic.");
E::CastRequest area_request{area_expression, caster, {}, Magic::Semantics::Point{20000, 0, 0}};
auto launch = require(runtime->invoke(area_request, actor_knowledge));

// Later, the game's collision owner establishes a real terrain contact.
// Advance to that contact time before submitting its trusted notification.
require(runtime->advance_to(runtime->tick() + 50));
auto impact = require(runtime->impact({launch.launched.front().token, {}, {1500, 0, 0}}));
```

For an actor-hit expression, supply the actual struck `E::Entity` as `contact`.
Terrain has no fabricated actor identity. These are trusted collision
notifications; the game must establish actual contact and enforce the frozen
delivery's filters and range, rather than forwarding arbitrary player requests
as impacts.

For an area, `Spatial::select_sphere` returns the complete finite recipient set
or refuses. The runtime checks identities, duplicates, exclusions and bounds,
then uses that one selection for the entire ordered bundle. Projectile
retirement and all payload effects stage in one transaction. A failed impact
preserves the pending projectile and prior game state; a successful impact
consumes it once. Expire or cancel a flight without a collision to retire it
without payload.

### Optional reference gameplay model

`World::Host` is a separate concrete simulation with its own `ActorSpec`,
objects, scene cells, health, mana, action economy and gameplay policies.
`World::Session` wraps that same model with full actor/object projections and
proposed snapshots. It is useful when a game deliberately adopts that model; it
is not the actor-independent capability boundary described above.

To invoke an expression through this optional model, include
`<magic/language-reference-casting.h>` and use the moved `Casting::make_request`
adapter. The primary `<magic/language-casting.h>` header exposes no world
classes. This fragment uses the `C` alias and `require` helper above, but
assumes a separate reference `World::Host& host` and reference-world selected
IDs:

```cpp
#include <magic/language-reference-casting.h>

// Assumes profile/expression, persisted knowledge and live reference Host IDs.
namespace W = Magic::World;
const std::vector<W::Binding> selections{{"target", a}, {"partner", b}};
auto request = require(C::make_request(expression, caster, actor_knowledge, selections));
request.quote = require(host.quote(request));
auto receipt = require(host.invoke(request));
```

Here `a`, `b` and `caster` are `World::EntityId` values, distinct from opaque
`Execution::Entity`. Existing callers of `make_request` must add the reference
header. Rebuild consumers of the changed public headers and libraries, including
the new `NumericBinding{role, value}` representation.

The preparation bridge owns literal effect descriptions, per-derivation
evidence, original source and the exact profile. It also emits a
compiler-validated program with canonical numeric controls for reference
invocation. Direct profiles declare arity variants using `slotN.target`,
`slotN.amount` and `slotN.duration`. `delivery_abilities` declares
one-through-four-effect projectile variants using `caster`, `aim`, `cast.range`,
`cast.radius` and per-effect amount/duration slots; recipients are resolved at
collision, so these variants have no A/B target admission policy. The optional
`projectile_ability` field retains compatibility with the older one-damage
contact burst when no new delivery variants are configured. Unsupported compiled
constructs remain inspectable without an accepted casting expression. No
portable expression codec is provided.

`Host::quote` and `Host::invoke` enforce this reference model's ability
ownership, actions, target policies, caps, resource payment and atomic
execution. Canonical quantities read its released invocation snapshot. For
direct effects the sample rules use a 30-metre range with line of sight and
effect, default power cap 100, and duration cap 60 seconds. Its illustrative
mana price is `2 + effect count + sum(strength + duration in seconds)`. Repeated
support pays for each effect. The legacy one-damage contact burst adds strength,
rounded-up metres of travel and rounded-up metres of radius to a three-mana
launch fee; the eight-point, 20-metre, 20-foot example costs 38 mana. New
delivered bundles use their authored arity policy. Game-port applications supply
their own policy through `admit`; those sample reference prices are not
automatically imposed.

Prices, caps and reference abilities are editable data in `game-rules.json`.
`projects/magic/tools/generate-language-rules.py` regenerates the sample arity
variants; runtime loads JSON without running that authoring tool. The larger
native semantic catalog remains available to `World::Host`; only the finite
casting effects and deliveries described here have capability execution
adapters. This change does not migrate every native operation or catalog spell
to `Execution::Runtime`.

Reference `Host::advance_to` and `Session::advance_to` also obey their finite
operation work and storage budgets. A large time advance can refuse without
publishing partial state; callers can advance in smaller increments within those
budgets. This is reference simulation work, including its projectile movement,
not an implicit physics or action-policy requirement of the capability runtime.

### Packages, bounds and sandbox

The bounded frontend allows 8,388,608 work units and 8,388,608 cumulative
retained bytes by default. A composed grammar permits up to 4096 definitions.
Input, token, depth and alternative limits remain bounded; callers may tighten
them. The storage limit is a cumulative charge, not that much resident memory
per spell. Exhaustion refuses the whole preparation. A file change or reused ID
does not change an already prepared expression.

Run the optional reference sandbox from the build tree:

```sh
build/magic-system-verify/projects/magic/magic_spell projects/magic/content/languages en "burn target A for 8 points"
build/magic-system-verify/projects/magic/magic_spell projects/magic/content/languages en "bolt 20 m cold 8 and chill 3 s" --inspect
build/magic-system-verify/projects/magic/magic_spell projects/magic/content/languages en "orb 20 m blast 20 ft froid 8 et lenteur für 3 sekunden" --module=modules/en.with.fr.de.delivery.parts.json --inspect
```

`--inspect` reports normalized quantities and word count. Ordinary sandbox
output uses the concrete reference `Host`; it does not demonstrate a production
game's capability adapter or autonomous projectile physics. The SDK installs the
JSON packages under `share/cheryl/magic/languages` and exports
`Cheryl_MAGIC_LANGUAGE_DATA_DIR` for application-owned file loading. Copy and
edit those files for game-specific language data without embedding vocabulary in
C++.

## Spellcode and language

The current engine spellcode is structured JSON, also expressible directly as a
`Magic::Semantics::Node` tree. It describes operations, typed quantities,
selectors and composition. For example, this generated expression deals eight
fire damage to the external role `target`:

```json
{
  "kind": "atom",
  "operation": "damage",
  "target": {"kind": "role", "role": "target"},
  "payload": {"kind": "damage", "amount": 0, "type": "fire"},
  "parameters": [{
    "parameter": "amount",
    "expression": {"kind": "literal", "dimension": "health", "value": 8}
  }]
}
```

The parameter expression supplies the amount; the payload's zero is its template
placeholder. The semantic compiler validates the completed expression against
the selected registry. A program does not contain a live actor selected by the
word `target`: the game supplies that role when admitting the cast.

The older `<magic/language.h>` interface remains available. Its string templates
produce the older Common text syntax and `Magic::PlanHandle`. The new
`<magic/language-frontend.h>` interface produces the current structured
spellcode and `Magic::Semantics::ProgramHandle` directly. Its data files are a
separate schema, even though both package formats currently use `"schema": 1`.

## Three independent data owners

| File | Owner | Responsibility |
| --- | --- | --- |
| [meanings.json](../../../projects/magic/content/frontend/meanings.json) | `Frontend::Meanings` | Typed semantic templates shared by surface grammars. |
| [forward.json](../../../projects/magic/content/frontend/forward.json), [reverse.json](../../../projects/magic/content/frontend/reverse.json) | `Frontend::Pack` | Vocabulary, senses, word order, composition patterns and typed construction. |
| [units.json](../../../projects/magic/content/frontend/units.json) | `Frontend::Units` | Game-selected exact conversion from unit identities to native quantities. |

All three have `schema`, `id` and positive `revision` fields. Loaders reject
unknown fields, duplicate JSON keys, invalid references and resource exhaustion.
Their handles own immutable definitions. Candidates retain their originating
pack, meanings and unit profile; compiled programs retain the semantic registry.
`content()` exposes canonical package content, allowing callers to distinguish
changed data even when an author reuses an ID and revision. It is not an
execution permission or a portable saved-program format.

A meanings document additionally contains `meanings`. Each entry has `id`,
`parameters`, `result` and `template`. A formal parameter is
`{"name":"amount","type":{"kind":"number","dimension":"health"}}`.
`{"$argument":"amount"}` substitutes that complete typed value into a template;
it is not string interpolation. Each declared parameter must appear in the
template, and a marker object contains only `$argument`.

A grammar document additionally contains `locale`, `school`, `start`, `case`,
`tokenization`, `categories`, `lexicons` and `productions`. Category entries
declare `id` and `type`. Lexicons declare `id`, `type` and `entries`; each entry
declares a sense `id`, nonempty surface `forms`, and a typed `value`.
Productions declare `id`, `category`, `concepts`, `pattern` and typed `output`.
`concepts` contains explicit content-knowledge IDs. Locale and school identify
data; they do not select native game behavior or a clock rate.

## Types, patterns and construction

Type objects use `kind`: `integer`, `text`, `identity`, `selector`, `number`,
`expression` or `expression_list`. Only `number` has a required `dimension`:
`scalar`, `health`, `integrity`, `distance`, `duration`, `temperature`,
`volume`, `ratio` or `check_points`. An identity is a bounded ASCII ID; a
selector or expression is a structured object; an expression list is an array of
expressions. The semantic compiler performs final native schema and registry
validation.

Pattern nodes are:

| Pattern | Meaning |
| --- | --- |
| A nonempty JSON string | Match its literal tokens. |
| `{"kind":"integer","name":"amount","min":1,"max":100}` | Capture a signed ASCII integer within inclusive bounds. |
| `{"kind":"lexeme","name":"subject","lexicon":"subjects"}` | Capture a typed sense value. |
| `{"kind":"reference","name":"body","category":"effect"}` | Capture a child construction. |
| `{"kind":"repeat","name":"steps","category":"effect","separator":"then","min":2,"max":4}` | Capture an ordered expression list. |

Category dependencies form a DAG, every production consumes input, and captures
have distinct names within a production. Matching consumes the whole phrase.
Repeats compose structured expressions rather than joining generated code text.

Output builders support capture, literal, meaning invocation, quantity and list.
For example:

```json
{"capture":"subject"}
```

```json
{"meaning":"effect.damage","arguments":{
  "subject":{"capture":"subject"},
  "element":{"capture":"element"},
  "amount":{"quantity":{
    "magnitude":{"capture":"amount"},
    "unit":{"capture":"unit"},
    "dimension":"health"
  }}
}}
```

A literal declares its type, for example
`{"literal":"fire","type":{"kind":"identity"}}`. A list builder such as
`{"list":[{"capture":"first"},{"capture":"second"}]}` produces an
`expression_list`; each child must be an `expression`. A repeated expression
category also yields an `expression_list`. Its pattern has no text `join` field.

A meaning invocation must supply its declared arguments with their complete
types. Quantity construction requires an integer magnitude and a unit identity.
A units document contains a `units` array whose entries declare `id`,
`dimension`, `numerator` and `denominator`; both ratio parts are positive
integers no greater than one billion. Conversion is exact: `magnitude *
numerator / denominator`. Wrong dimensions, overflow, missing unit profiles and
nonintegral native results remain recognized unsupported candidates. They are
never rounded. The fixture's second is ten native ticks because
[units.json](../../../projects/magic/content/frontend/units.json) explicitly
says so.

Case policy is `exact` or `ascii-insensitive`. Tokenization is `whitespace` or
`unicode-scalars`; the latter groups signed ASCII digit runs and otherwise
matches individual UTF-8 scalars, allowing data to describe unspaced input.
Neither policy provides Unicode normalization, general Unicode case folding,
linguistic word segmentation or decimal-number syntax.

## Interpret and submit a cast

This lower-level example targets the optional reference simulator. Link
`Cheryl::Magic` and include `<magic/language-frontend.h>` plus
`<magic/world.h>`. For actor-independent game integration, use
`Casting::prepare` and the capability runtime above. Raw frontend interpretation
alone does not produce the finite casting plan required by `Execution::Runtime`.

Load the files as UTF-8 strings using application-owned file access. This
fragment assumes an existing `World::Host& host`, its semantic `registry`, and
valid `caster` and `target` actor IDs. `meanings_json`, `pack_json` and
`units_json` are the contents of the three files above:

```cpp
namespace F = Magic::Language::Frontend;
namespace S = Magic::Semantics;

// This local example reports errors by exception; applications can inspect expected instead.
auto require = []<class T, class E>(std::expected<T, E> result) -> T {
    if (!result)
        throw std::runtime_error(result.error().message);
    return std::move(*result);
};

auto meanings = require(F::load_meanings(meanings_json));
auto pack = require(F::load_pack(pack_json, meanings));
auto units = require(F::load_units(units_json));
F::Options options;
options.units = units;
options.compiler.inputs = {{"target", S::EntityKind::Actor},
                           {"caster", S::EntityKind::Actor}};
auto understood = require(F::interpret("deal 8 hp fire to target", pack, registry, options));
auto program = understood.accepted();
if (!program)
    throw std::runtime_error("Inspect interpretation status and candidates before casting.");
auto receipt = require(host.apply({program, caster, {{"target", target}}}));
```

The fragment also needs the standard `<expected>`, `<stdexcept>` and `<utility>`
headers. Interpretation is pure: it never calls or mutates a world. The
subsequent `Host::apply` uses ordinary permissions, costs, target binding and
atomic publication. `World::Session` accepts the same raw `CastRequest` when the
game intentionally uses the reference actor/world projection model. Knowledge
checks such as `Frontend::missing(candidate, knowledge)` inspect learned
content; they do not authorize a cast.

Examples with these fixture files:

| Pack | Phrase | Constructed behavior |
| --- | --- | --- |
| forward | `deal 8 hp fire to target` | Eight fire damage to the external target. |
| reverse | `target takes 8 hp fire` | The same program through a different word order. |
| forward | `together deal 8 hp fire to target then restore 3 hp to self` | Ordered damage and restoration to independent subjects. |
| forward | `fly target for 2 seconds` | A flight grant lasting twenty native ticks under this unit profile. |
| forward | `deal 3 grains fire to target` | Exactly two native health units of damage. |
| forward | `deal 1 grains fire to target` | Unsupported: conversion would require a fraction of a native health unit. |

`Complete` means one accepted program. `Ambiguous` preserves multiple distinct
interpretations, including recognized unsupported alternatives. `Unsupported`
means a complete recognized construction failed typing, units or native semantic
validation. `Incomplete` and `Unrecognized` include the furthest original source
span and bounded expectations. Budget exhaustion refuses the whole
interpretation. Inspect `Candidate::spellcode`, `diagnostic`, `origins`,
`derivations` and `requirements` for explanation. Origins connect generated JSON
pointers to original UTF-8 byte ranges; native backend diagnostics are retained
separately.

This is infrastructure for finite, editable language data. It does not infer
unspecified vocabulary, resolve live-world referents, implement complete
languages, or guarantee that every possible spell program is supported by a
particular game.

The [public frontend
declarations](../../../projects/modules/world/magic/include/magic/language-frontend.h)
and [maintained consumer
example](../../../projects/magic/tests/language-frontend.cpp) provide the exact
C++ contract and complete fixture setup.
