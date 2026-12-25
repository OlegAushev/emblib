# FSM и HFSM: состояние в контексте

`emb::fsm::finite_state_machine<StateList>` и
`emb::fsm::hierarchical_state_machine<Hierarchy>` предоставляют статические
операции. Тип контекста выводится при вызове. Каждый контекст владеет своим
объектом типа `machine::state_type`. Машина не выделяет память в куче.

## Плоская машина

```cpp
#include <emb/fsm/fsm.hpp>

namespace pump {

struct idle {
  static constexpr int id = 0;
  static constexpr bool has_entry_action = false;
  static constexpr bool has_exit_action = false;
};
struct running {
  static constexpr int id = 1;
  int remaining;
};
struct run { int ticks; };
struct tick {};

using machine = emb::fsm::finite_state_machine<emb::typelist<idle, running>>;
using next = machine::next_state_type;

struct context {
  machine::state_type execution;
  bool enabled = false;
};

constexpr auto& state_of(context& c) { return c.execution; }
constexpr auto const& state_of(context const& c) { return c.execution; }

constexpr void on_entry(running&, context& c) { c.enabled = true; }
constexpr void on_exit(running&, context& c) { c.enabled = false; }

constexpr next on_event(run const& e, context&)
{
  if (e.ticks <= 0) return {};
  return machine::transition_to<running>(e.ticks);
}

constexpr next on_event(idle&, tick const&, context&) { return {}; }
constexpr next on_event(running& s, tick const&, context&)
{
  if (--s.remaining == 0) return idle{};
  return {};
}

static_assert([] {
  context c;
  machine::start(c, idle{});
  machine::dispatch(c, run{2});
  machine::dispatch(c, tick{});
  if (!c.enabled || state_of(c).get<running>().remaining != 1) return false;
  machine::dispatch(c, tick{});
  if (c.enabled || !state_of(c).is<idle>()) return false;
  machine::stop(c);
  return !state_of(c).active();
}());

} // namespace pump
```

В `start`, `dispatch` и `stop` контекст передаётся первым. В обработчиках
`on_entry`, `on_exit` и `on_event` он всегда последний. Общий обработчик
`on_event` получает только событие и контекст.

Обе перегрузки `state_of` возвращают ссылку на одно хранилище. Все функции
машина находит через ADL. Объявите их в пространстве имён контекста или
другого аргумента, до первого использования машины. При раздельной компиляции
включайте одинаковый набор объявлений во все единицы трансляции, где
инстанцируются операции.

По умолчанию каждому состоянию нужны `on_entry` и `on_exit` с результатом
`void`. В типе состояния можно объявить два независимых признака типа
`static constexpr bool`: `has_entry_action` для входа и `has_exit_action`
для выхода. Если признак не указан, его значение равно `true`.

При `false` машина пропускает действие. Если для этого состояния и контекста
есть подходящая перегрузка, в том числе шаблонная, компилятор выдаст ошибку.
При вызове `start`, `dispatch` или `stop` проверяются все листовые и составные
состояния. Отключение действий не меняет порядок создания и разрушения объектов.

Каждый лист задаёт уникальный `static constexpr id` общего целочисленного
типа или типа перечисления. Лист должен допускать конструирование перемещением.
`machine::start<running>(c, 2)` конструирует начальный лист сразу в хранилище.

## Иерархия

В примере можно заменить определение `machine` и добавить корень с действием
только при входе:

```cpp
#include <emb/fsm/hfsm.hpp>

// В namespace pump, после определения idle и running:
struct root {
  static constexpr bool has_exit_action = false;
};
using tree = emb::fsm::composite<root, emb::fsm::initial<idle>, running>;
using machine = emb::fsm::hierarchical_state_machine<tree>;

// После определения context:
constexpr void on_entry(root&, context& c) { c.enabled = false; }
```

У каждого составного узла ровно один начальный ребёнок `initial<...>`.
`machine::start(c)` спускается от корня до начального листа.
`transition_to<S>(args...)` следует тому же правилу для узла `S` и передаёт
аргументы листу. Составные состояния конструируются без аргументов и могут
быть неперемещаемыми.

`dispatch(c, event)` передаёт одно событие по `Event const&`. Для каждого
листа при компиляции выбирается ближайший обработчик. При отсутствии
`on_event(s, event, c)` поиск продолжается у родителя, после корня — у
`on_event(event, c)`. В плоской машине после листа сразу проверяется общий
обработчик. Событие должно иметь обработчик на каждом пути.

## Результат `dispatch`

Если обработчики возвращают только переход, `dispatch` возвращает `void`.
В этом случае каждый результат должен неявно преобразовываться в
`machine::next_state_type`:

* `return {};` в функции с явным типом результата `machine::next_state_type`
  и `return machine::no_transition();` завершают обработку на месте.
* `return idle{};` и `return machine::transition_to<idle>();` запрашивают переход.
* `return machine::propagate();` в HFSM передаёт событие выше. За последним
  обработчиком распространение завершается без перехода.

`machine::next_state_type` хранит `no_transition_t`, для HFSM также `propagate_t`,
либо объект листа в `std::variant`. Временный объект целевого листа может
быть создан уже в обработчике. Его перемещение в хранилище происходит позже.

Чтобы передать выходное значение вызывающему коду, верните из обработчика
`machine::reaction<Output>`. Это агрегат с полями
`machine::next_state_type transition` и `Output output`. `dispatch` возвращает
`output` по значению, в том числе при отсутствии перехода. Если обработчик
запросил переход, `dispatch` сначала выполняет его вместе с действиями выхода
и входа.

Например, при отмене работы насоса обработчик записывает в `output` число
оставшихся тактов. Вызывающий код получает его после перехода в `idle`:

```cpp
namespace pump {

struct cancel {};

constexpr machine::reaction<int> on_event(idle&, cancel const&, context&)
{
  return {{}, 0};
}

constexpr machine::reaction<int> on_event(running& s, cancel const&, context&)
{
  return {.transition = idle{}, .output = s.remaining};
}

static_assert([] {
  context c;
  machine::start(c, idle{});
  machine::dispatch(c, run{3});
  machine::dispatch(c, tick{});
  auto remaining = machine::dispatch(c, cancel{});
  if (remaining != 2 || c.enabled || !state_of(c).is<idle>()) return false;
  if (machine::dispatch(c, cancel{}) != 0) return false;
  machine::stop(c);
  return true;
}());

} // namespace pump
```

Тип результата `dispatch` выводится отдельно для каждой машины, типа контекста
и типа события. Если одна перегрузка возвращает `machine::reaction<Output>`,
все найденные перегрузки должны возвращать `machine::reaction<Output>` с тем же
типом `Output`. Проверяются также составные состояния и общий обработчик, даже
если их перекрывают обработчики листьев. При смешении двух вариантов или
разных типов `Output` вызов `dispatch` не проходит проверку ограничений.

`Output` должен быть объектным типом, допускающим конструирование перемещением.
Конструктор по умолчанию, копирование и присваивание не требуются. Если `output`
содержит ссылки или указатели на покидаемые состояния, при переходе они
теряют силу.

В HFSM `return {machine::propagate(), output};` передаёт событие выше.
Если найден следующий обработчик, его реакция целиком заменяет предыдущую.
Если выше обработчиков нет, `dispatch` возвращает `output` последнего
вызванного обработчика без перехода.

## Порядок перехода и доступ к состояниям

1. Обработчики события выбирают результат.
2. `on_exit` вызывается от листа вверх до общего предка, исключая его.
   Все действия выхода видят полный старый путь.
3. Покидаемые объекты разрушаются снизу вверх.
4. Новые объекты создаются в хранилище сверху вниз.
5. `on_entry` вызывается сверху вниз. Все действия входа видят полный новый путь.

Общие предки сохраняют свои данные и адреса. При самопереходе лист
пересоздаётся. Переход на активного предка выбирает его начальный лист.
Ссылки и указатели на покидаемые состояния теряют силу при разрушении.

| Запрос к `state_of(c)` | Результат |
| --- | --- |
| `active()` | Есть активный лист |
| `id()`, `try_id()` | Идентификатор листа; `try_id()` возвращает `std::optional` |
| `is<S>()`, `is_any_of<S, T, ...>()` | Принадлежность пути, включая составные состояния; для `is_any_of` нужны хотя бы два разных типа без повторов |
| `get<S>()`, `get_if<S>()` | Ссылка или указатель на объект с учётом константности контекста |
| `visit(visitor)` | Вызов с `Leaf&` или `Leaf const&` для текущего листа в зависимости от константности хранилища; тип результата должен совпадать для всех листьев |
| `for_each_active(visitor)` | По одному вызову для каждого состояния от корня до активного листа включительно. В плоской машине — один вызов для листа |
| `fold_active(init, f)` | Левая свёртка от корня до активного листа включительно. Возвращает результат того же типа, что и `init` |

Все три метода обхода передают `S&` для изменяемого хранилища и `S const&`
для константного. Например, перед переходом в аварийное состояние можно
записать в журнал данные всех активных состояний:

```cpp
std::as_const(state_of(c)).for_each_active([&](auto const& s) {
  inspect(s, log);
});
```

`for_each_active` и `fold_active` на каждом шаге вызывают один и тот же
функциональный объект как lvalue, без копирования. Он должен принимать каждый
тип состояния в иерархии. Если `inspect` определена только для части состояний,
используйте `if constexpr (requires { inspect(s, log); })` внутри посетителя.

`for_each_active` игнорирует результаты вызовов и возвращает `void`.
`fold_active` принимает аккумулятор `init` по значению. Для каждого активного
состояния метод выполняет `init = std::invoke(f, std::move(init), state)`.
Тип аккумулятора `T` фиксирован: результат каждого вызова должен быть пригоден
для присваивания в `init`. Аккумулятор может быть перемещаемым и некопируемым.
Обход всегда доходит до листа, даже если промежуточный результат равен `false`.

Например, так можно подсчитать число активных состояний, включая корень и лист:

```cpp
auto depth = state_of(c).fold_active(0, [](int n, auto const&) {
  return n + 1;
});
```

Для плоской машины `depth` равен `1`, для иерархии `pump` выше — `2`.

До `start` и после `stop` проверки возвращают `false`, `try_id()` —
`std::nullopt`, `get_if` — `nullptr`. Для `id()` нужен активный лист, для
`get<S>()` — активный `S` (`EMB_PRE`). Хранилище нельзя копировать,
перемещать или напрямую переключать на другое состояние. Для вызова действий
выхода владелец должен вызвать `stop(c)` до разрушения контекста.

Повторный `start`, а также `dispatch`, `stop`, `visit`, `for_each_active`
и `fold_active` на неактивной машине вызывают `EMB_PANIC` и в Release.

`visit`, `for_each_active` и `fold_active` можно вызывать из `on_entry`,
`on_exit`, `on_event` и вкладывать друг в друга. Защита от повторного входа
действует на протяжении всего обхода. Вложенный вызов `start`, `stop` или `dispatch`
с тем же хранилищем вызывает `EMB_PANIC`, даже если посетитель захватил
изменяемую ссылку на контекст. Другими экземплярами машины можно управлять
независимо. Доступ из нескольких потоков или прерываний требует внешней
синхронизации.

`emb::fsm::command::read<Channel>(c)` выбирает источник по текущему листу.
`deliver<Channel>(c)` сначала читает команду, затем передаёт событие в
машину. `deliver_all<Channels>(c)` повторяет выбор перед каждым каналом
в порядке списка, поэтому учитывает переходы от предыдущих команд. Обе функции
доставки игнорируют возвращаемые значения `dispatch`.
