# FSM и HFSM: контекстная и функциональная модели

В `emb::fsm` контекстная машина может быть плоской или иерархической.
Функциональная машина работает с плоским списком состояний.

| Модель | Тип машины | Шаг |
| --- | --- | --- |
| Контекстная FSM и HFSM | `state_machine<Root>` | `machine::process(path, input)` |
| Функциональная FSM | `functional_state_machine<StateList>` | `machine::step(state, inputs...)` |

Контекстная машина изменяет состояние и контекст на месте. Её операции
`start`, `process` и `stop` возвращают `void`. Эту модель удобно использовать,
если при переходах нужно управлять оборудованием или ресурсами.

Функциональная машина работает со значениями. `initial` создаёт начальное
состояние, `step` вычисляет следующее и при необходимости возвращает
выходное значение (`output`). Одно и то же копируемое состояние можно передать
в несколько вызовов `step` с разными входными данными.

Входом (`input`) может быть событие, команда или снимок сигналов за один такт.
`process` принимает один вход, `step` — любое число входов, в том числе ноль.
Каждый вход передаётся по константной ссылке.

Операции машины статические. Машина хранит данные в `machine::state_type`
и не выделяет память в куче. У двух моделей разные типы хранилища даже при
одинаковом списке состояний.

## Контекстная модель

Подключите `<emb/fsm/state_machine.hpp>` или `<emb/fsm/fsm.hpp>`. Требуется
C++23 с поддержкой явных объектных параметров. Корень хранит общие данные,
зависимости и общие реакции. Владелец конструирует `machine::state_type`
с аргументами корня и управляет запуском, отправкой входных данных и остановкой.

В примере запуск насоса состоит из подготовки и работы. Команда `reset_stage`
возвращает машину к подготовке, сохраняя данные процедуры. Команда `restart`
заново начинает всю процедуру.

```cpp
#include <emb/fsm/state_machine.hpp>

namespace pump {
struct restart {};
struct reset_stage {};
struct ready {};
struct controller;
using next = emb::fsm::transition<controller>;

struct controller {
  using child_states = emb::typelist<struct idle, struct running>;
  using initial_state = idle;
  int starts = 0;
  constexpr next react(restart const&);
  constexpr next react(reset_stage const&);
  constexpr next react(ready const&);
};
struct idle {
  using parent_state = controller;
};
struct running {
  using parent_state = controller;
  using child_states = emb::typelist<struct preparing, struct pumping>;
  using initial_state = preparing;
  using node = emb::fsm::node<running>;
  int attempts = 0;
  constexpr void enter(this node& self);
};
struct preparing {
  using parent_state = running;
  using node = emb::fsm::node<preparing>;
  constexpr void enter(this node& self);
  constexpr next react(ready const&);
};
struct pumping {
  using parent_state = running;
};

using machine = emb::fsm::state_machine<controller>;

constexpr void running::enter(this node& self) { ++self.root().starts; }
constexpr void preparing::enter(this node& self) { ++self.parent().attempts; }
constexpr next controller::react(restart const&)
{
  return machine::transition_to<running>();
}
constexpr next controller::react(reset_stage const&)
{
  return machine::transition_to<preparing>();
}
constexpr next controller::react(ready const&)
{
  return machine::no_transition();
}
constexpr next preparing::react(ready const&)
{
  return machine::transition_to<pumping>();
}

static_assert(emb::fsm::handles_input<preparing, ready>);
static_assert(!emb::fsm::handles_input<idle, ready>);
static_assert([] {
  machine::state_type path;
  machine::start(path);
  machine::process(path, restart{});
  machine::process(path, ready{});
  machine::process(path, reset_stage{});
  bool kept = path.get<running>().attempts == 2 && path.root().starts == 1;
  machine::process(path, restart{});
  bool reset = path.get<running>().attempts == 1 && path.root().starts == 2;
  machine::stop(path);
  return kept && reset;
}());
} // namespace pump
```

### Описание дерева

* У корня нет `parent_state`. Каждый его потомок называет непосредственного
  родителя в `parent_state`. Тип состояния встречается в дереве один раз.
* У каждого составного состояния, включая корень, есть непустой список
  `child_states = emb::typelist<...>` и `initial_state` из этого списка.
  Лист не объявляет эти два псевдонима. Если у корня только листья, машина
  плоская (`machine::is_flat`). `machine::depth` — максимальное число рёбер
  от корня до листа.
* `machine::state_list` и `emb::fsm::leaf_states_t<Root>` перечисляют листья
  в порядке обхода в глубину. `emb::fsm::all_states_t<Root>` включает также
  составные состояния; родитель стоит перед детьми.
* `node<S>` публично наследует `S`. Поэтому `S` не может быть `final`.
  Все состояния допускают создание на месте без копирования и перемещения.
  Потомки конструируются без аргументов, с инициализацией значением.
  Объявляйте начальные значения полей явно, особенно при собственном
  конструкторе. Данные для следующего этапа сохраняйте в общем предке.

В заголовках ветвей можно заранее объявить `transition<Root>` как тип
результата. Соберите все определения в одном заголовке перед использованием
списков типов, хранилища и ограничений машины. Для проверки обработчиков
нужен также полный тип `Input`. Указывайте тип результата в объявлении `react`:
при `auto` до определения метода компилятор может пропустить эту перегрузку.
Нешаблонные методы с `this node& self` или `this node const& self` удобно
определять в `.cpp`, который включает собранное дерево. Методы с `this auto&`
и `this auto const&` шаблонные; в них для зависимого вызова может понадобиться
`self.template ancestor<running>()`.

### Реакции и переходы

`process(path, input)` принимает `Input const&`, где `Input` — объектный тип.
Для каждого возможного пути требуется хотя бы одна применимая реакция.
Поиск начинается с листа. Если вызов `s.react(input)` недоступен, поиск
продолжается у родителя. Каждый допустимый вызов, включая перекрытые реакции
предков, должен возвращать точно `machine::next_state_type`, то есть
`emb::fsm::transition<Root>`. Концепт `emb::fsm::handles_input<S, Input>`
проверяет корректность вызова на `node<S>&` без поиска по предкам.

| Результат `react` | Действие |
| --- | --- |
| `machine::no_transition()` | Сохранить конфигурацию и завершить обработку. |
| `machine::propagate()` | Передать тот же `input` следующему обработчику выше. При его отсутствии завершить обработку без перехода. |
| `machine::transition_to<T>()` | После возврата из реакции заново войти в `T` и его начальных потомков. |

Переход к корню запрещён. При переходе сохраняется общий префикс старого
пути и пути до **родителя цели** включительно. Для самоперехода листа
пересоздаётся лист. Повторный вход в составное состояние пересоздаёт и его
само. `enter()` и `leave()` независимы и необязательны; каждый допустимый
вызов должен возвращать `void`.

1. `leave()` от листа вверх видит полный старый путь.
2. Покидаемые узлы разрушаются снизу вверх.
3. Недостающие узлы создаются сверху вниз до нового листа.
4. `enter()` от первого нового узла до листа видит полный новый путь.

### Навигация и время жизни

`machine::state_type` — это `emb::fsm::path<Root>`. Корень создаётся вместе
с хранилищем. `start(path)` активирует корень и всю цепочку `initial_state`.
`stop(path)` выполняет выход до корня и разрушает потомков. Корень сохраняет
данные для следующего запуска. Владелец обязан вызвать `stop` перед разрушением
активного хранилища, пока зависимости ещё действительны.

`path.root()` доступен и вне работы. При `!path.active()` запросы `is<T>()`
и `get_if<T>()` возвращают `false` и `nullptr`. Тип `T` обозначает исходное
состояние. Ссылка или указатель на узел действительны до его разрушения,
в том числе при повторном входе по тому же адресу.

| Запрос | Результат |
| --- | --- |
| `self.parent()`, `self.ancestor<T>()`, `self.root()` | Узел непосредственного родителя, строгого предка или корня. |
| `is<T>()`, `is_any_of<A, B, ...>()` | На `path` проверяют активный путь, на узле — его потомков. Для `is_any_of` нужны хотя бы два различных типа без повторов. |
| `get_if<T>()`, `get<T>()` | Указатель на активный `node<T>` либо `nullptr`; для ссылки `get<T>()` вызывающий гарантирует активность `T` (`EMB_PRE`). |
| `path.visit(f)` | Вызывает `f` для листа. Результат должен иметь один тип для всех листьев. |
| `path.for_each_active(f)` | Вызывает `f` для каждого узла от корня до листа. |
| `path.fold_active(init, f)` | Проходит весь путь в том же порядке, на каждом узле вычисляет `init = f(std::move(init), s)` и возвращает накопленное значение. |

Посетители получают `node<S>&` или `node<S> const&`. Исходный тип доступен через
`node<S>::state_type`. Константность распространяется вверх и вниз по дереву.
Узлы и `path` нельзя копировать и перемещать. Корневой узел не даёт доступа
к операциям изменения конфигурации: для них нужен `path&`.

Во время реакций, действий и обходов разрешены вложенные чтения стабильного
пути. Вызовы `start`, `process` и `stop` для того же экземпляра запрещены.
Во время конструирования и разрушения узлов запрещено и чтение дерева.
Повторный запуск, обработка, остановка или обход при отсутствии требуемой
активности, разрушение активного пути и нарушения этих запретов приводят
к `EMB_PANIC` и в Release. Защита действует на один экземпляр. Доступ из
разных потоков и прерываний требует внешней синхронизации.

Все шесть операций машины объявлены `constexpr` и `noexcept`. Пользовательские
методы могут быть без `noexcept`; выход исключения за границу операции машины
приводит к `std::terminate()`. Самостоятельный обход восстанавливает разрешение
на операции и при выходе по исключению.

## Функциональная модель

`machine::step(state, inputs...)` вычисляет один шаг автомата. Машина один раз
вызывает `react` для активного состояния и передаёт все входы в указанном
порядке. Например, `step(state, event, config)` вызывает
`react(std::move(s), event, config)`, а `step(state)` — `react(std::move(s))`.
Для последовательной обработки событий вызывайте `step` для каждого события,
передавая полученное состояние в следующий вызов.

Обработчик, который принимает состояние по значению, может изменить локальную
переменную `s` и вернуть её, сохранить прежнее значение или вернуть состояние
другого типа. Если выходное значение не требуется, `step` возвращает только
следующее состояние.

При запуске таймера команда `arm` задаёт длительность, а `limits` — её верхнюю
границу. На каждом такте машина возвращает оставшееся время. Снимок `sample`
задаёт прошедшее время и уровень сигнала сброса. В этом примере шаг без входов
означает один такт без сброса:

```cpp
#include <emb/fsm/functional_fsm.hpp>

#include <algorithm>
#include <utility>

namespace timer {

struct idle {};
struct running {
  unsigned remaining;
};
struct arm { unsigned duration; };
struct limits { unsigned max_duration; };
struct sample {
  unsigned elapsed;
  bool reset;
};

using states = emb::typelist<idle, running>;
using machine = emb::fsm::functional_state_machine<states>;
using result = machine::result<unsigned>;

constexpr machine::result<void> react(auto const&,
                                      arm const& input,
                                      limits const& config)
{
  auto const duration = std::min(input.duration, config.max_duration);
  if (duration == 0) return idle{};
  return running{duration};
}

constexpr result react(emb::listed_in<states> auto s, sample const&)
{
  return {std::move(s), 0};
}

constexpr result react(running s, sample const& input)
{
  if (input.reset || input.elapsed >= s.remaining) return {idle{}, 0};
  s.remaining -= input.elapsed;
  return {s, s.remaining};
}

constexpr result react(emb::listed_in<states> auto s)
{
  return react(std::move(s), sample{1, false});
}

static_assert([] {
  auto state = machine::initial<idle>();
  if (machine::step(state, sample{2, false}).output != 0) return false;
  state = machine::step(std::move(state), arm{8}, limits{5});
  auto const snapshot = state;

  if (machine::step(snapshot).output != 4) return false;
  auto [next, left] = machine::step(snapshot, sample{2, false});
  if (left != 3 || next.get<running>().remaining != 3) return false;
  auto reset = machine::step(snapshot, sample{2, true});
  if (reset.output != 0 || !reset.state.is<idle>()) return false;
  return snapshot.get<running>().remaining == 5;
}());

} // namespace timer
```

`machine::initial<running>(5u)` конструирует `running` сразу в хранилище.
Готовое значение любого состояния из списка неявно преобразуется в
`machine::state_type`, например `machine::state_type state = idle{};`.
У функциональной машины нет `start`, `stop` и `active`.
`state_of`, `enter`, `leave` и признаки действий не используются.

### Выбор обработчика

Для каждого состояния `s` из списка машины должен быть допустим вызов
`react(std::move(s), inputs...)`. Если хотя бы для одного состояния перегрузка
отсутствует или вызов неоднозначен, `step` с такими входами недоступен.
Поиск через ADL учитывает тип состояния и типы всех входов. Объявляйте реакции
рядом с типами состояний: так разные автоматы могут обрабатывать один и тот же
тип события в своих пространствах имён.

В примере общий обработчик `arm` принимает состояние по `auto const&`: для
запуска таймера достаточно команды и настроек. Общий обработчик `sample` принимает
состояние по значению и возвращает его с нулевым остатком времени.
`emb::listed_in<states>` ограничивает шаблон типами из списка `states`.
Можно указать и отдельный список для группы состояний.

Для `running` обе перегрузки `sample` принимают состояние по значению.
По обычным правилам C++ компилятор выбирает нешаблонную перегрузку.
Учитывайте, что `step` передаёт состояние через `std::move`: шаблон с `auto&&`
может оказаться предпочтительнее перегрузки с `running const&`.

### Копирование и перемещение

`step(state, inputs...)` копирует состояние, `step(std::move(state), inputs...)`
передаёт его перемещением. Если хотя бы одно состояние некопируемое, используйте
вторую форму или передайте временное значение. Копирование и присваивание
доступны на тех же условиях, что и у `std::variant` всех типов состояний.
Самому `step` присваивание не требуется: результат можно принять в новую
переменную.

`step` передаёт активное состояние из своего локального хранилища в `react`
перемещением. Если обработчику достаточно доступа для чтения, он может принять
`State const&`. Все входы `step` принимает по константной ссылке
(`Inputs const&... inputs`) и передаёт в `react` в том же порядке.

Снимок `auto snapshot = state` можно сохранить в памяти и позднее восстановить
присваиванием `state = snapshot`, если состояния поддерживают эти операции.
При копировании действуют обычные правила копирования типов состояний,
в том числе для указателей на внешние объекты.

### Результат `react` и `step`

| Выход | Тип результата | Сохранение состояния в `react` |
| --- | --- | --- |
| Нет | `machine::result<void>` = `machine::state_type` | `return s;` |
| Тип `T` | `machine::result<T>` с полями `state`, `output` | `return {s, output};` |

Без выхода обработчик также может вернуть конкретный тип состояния, например
`idle`. `step` преобразует его в `machine::state_type`. Для перемещения
состояния в поле результата с выходом используйте `return {std::move(s), output};`.
Вычислите `output` до перемещения, если для этого нужны данные из `s`.

Тип результата зависит от машины, типов входов и их порядка. Учитываются только
перегрузки, выбранные для состояний из списка машины. Если хотя бы одна из них
возвращает выходное значение, все они должны возвращать `machine::result<T>`
с тем же типом `T`. При несовпадении типов `step` не проходит проверку ограничений.

Выходное значение должно иметь объектный тип, допускающий конструирование
перемещением. Конструктор по умолчанию, копирование и присваивание не требуются.
Не возвращайте в `output` указатели или ссылки на состояние, полученное в `react`:
время его жизни заканчивается к моменту возврата из `step`.

`result` — шаблон-псевдоним. Если вспомогательная функция принимает
`machine::result<T> const&`, компилятор не выводит `T` из этого параметра.
Укажите `T` явно или примите результат целиком через `auto const&`.

В функциональной модели `get`, `get_if` и `visit` дают доступ к состоянию
только для чтения, даже через изменяемое хранилище. Во время вызова `visit`
не перемещайте исходное значение и не присваивайте ему новое состояние:
посетитель может ещё использовать ссылку на него.

### Идентификатор для телеметрии

Если протокол задаёт коды состояний, их можно объявить в самих листьях
и получить код активного листа через `visit`:

```cpp
enum class code { idle = 10, running = 20 };
struct idle { static constexpr auto id = code::idle; };
struct running { static constexpr auto id = code::running; };

constexpr code telemetry_code(auto const& state)
{
  return state.visit([](auto const& s) { return s.id; });
}
```

`id` — поле приложения. Библиотека не требует его наличия и не проверяет
уникальность кодов. Для контекстной машины вызывайте `telemetry_code`
только при `state.active()`.

## Переход с прежнего API

* Для контекстной машины объедините прежний контекст и корень. Разнесите
  связи по типам состояний, сделайте реакции и действия методами. Удалите
  пустые действия и флаги их наличия. Сохраните поглощающие реакции:
  замените `return {};` на `return machine::no_transition();`.
* Замените `state_of(ctx)` собственным полем `machine::state_type` у владельца.
  Запускайте машину через `start(path)`. Замените `return S{};` на
  `return machine::transition_to<S>();`, инициализацию перенесите в `enter()`.
  Для перезапуска из корня используйте `stop` и `start` у владельца.
* Выбор команд и порядок их доставки задаёт приложение. Перед обновлением
  зависимости перенесите чтение команд из библиотечных каналов к владельцу:
  получите значение через `path.visit`, завершите обход и вызовите `process`.
  Если выбор следующей команды зависит от результата предыдущей, повторите
  чтение после перехода.
* Для функциональной машины подключите `<emb/fsm/functional_fsm.hpp>`. Замените
  объявление пустого хранилища и `start` на
  `auto state = machine::initial<State>(args...)`. Уберите `stop`.
* Если функциональная машина использовала дерево, перечислите его листья
  в `functional_state_machine<emb::typelist<...>>`. В `initial` явно указывайте
  начальное состояние. Общую логику перенесите в шаблон `react` или в функцию,
  которую вызывают нужные обработчики. Для условной передачи управления вместо
  `propagate()` вызовите эту функцию явно.
* В функциональной машине замените `react(Input const& input)` на
  `react(auto const&, Input const& input)`. Чтобы сохранить или изменить
  состояние в общем обработчике, примите его по значению:
  `react(auto s, Input const& input)`.
* В функциональной машине замените `for_each_active` и `fold_active` вызовом
  `visit`: посетитель получает единственное текущее состояние.
* В функциональной машине замените `reaction<T>` и `evaluation<T>` на `result<T>`,
  а `next_state_type` — на `result<void>`. Вместо `transition_to<S>(args...)`
  возвращайте `S{args...}` или `machine::initial<S>(args...)`. Для сохранения
  состояния вместо `no_transition()` или пустого запроса верните само состояние.
* Вместо `evaluate(state, input)` или `process(state, input)` используйте
  `step(state, input)`. Сохраните новое состояние или примите оба поля через
  `auto [next, output]` и передайте `next` в следующий вызов `step`.
