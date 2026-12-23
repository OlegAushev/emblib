# FSM и HFSM: состояние в контексте

`emb::fsm::finite_state_machine<StateList>` и
`emb::fsm::hierarchical_state_machine<Hierarchy>` предоставляют статические
операции. Тип контекста выводится при вызове. Каждый контекст владеет своим
объектом типа `machine::state_type`. Машина не выделяет память в куче.

## Плоская машина

```cpp
#include <emb/fsm/fsm.hpp>

namespace pump {

struct idle { static constexpr int id = 0; };
struct running {
  static constexpr int id = 1;
  int remaining;
};
struct run { int ticks; };
struct tick {};
struct extend { int ticks; };
struct time_left {};

using machine = emb::fsm::finite_state_machine<emb::typelist<idle, running>>;
using result = machine::next_state_type;

struct context {
  machine::state_type execution;
  bool output = false;
};

constexpr auto& state_of(context& c) { return c.execution; }
constexpr auto const& state_of(context const& c) { return c.execution; }

constexpr void on_entry(idle&, context&) {}
constexpr void on_exit(idle&, context&) {}
constexpr void on_entry(running&, context& c) { c.output = true; }
constexpr void on_exit(running&, context& c) { c.output = false; }

constexpr result on_event(run const& e, context&)
{
  if (e.ticks <= 0) return {};
  return machine::transition_to<running>(e.ticks);
}

constexpr result on_event(idle&, tick const&, context&) { return {}; }
constexpr result on_event(running& s, tick const&, context&)
{
  if (--s.remaining == 0) return idle{};
  return {};
}

constexpr void on_notification(running& s, extend const& e, context&)
{
  if (e.ticks > 0) s.remaining += e.ticks;
}
constexpr void on_notification(extend const&, context&) {}

constexpr int on_query(running const& s, time_left const&, context const&)
{
  return s.remaining;
}
constexpr int on_query(time_left const&, context const&) { return 0; }

static_assert([] {
  context c;
  machine::start(c, idle{});
  machine::dispatch(c, run{1});
  machine::notify(c, extend{1});
  if (machine::query(c, time_left{}) != 2) return false;
  machine::dispatch(c, tick{});
  if (!c.output || state_of(c).get<running>().remaining != 1) return false;
  machine::dispatch(c, tick{});
  if (c.output || !state_of(c).is<idle>()) return false;
  if (machine::query(c, time_left{}) != 0) return false;
  machine::stop(c);
  return !state_of(c).active();
}());

} // namespace pump
```

В операциях машины контекст передаётся первым, в обработчиках — последним.
Общий обработчик получает только событие или запрос и контекст.

Обе перегрузки `state_of` возвращают ссылку на одно хранилище. Все функции
машина находит через ADL. Объявите их в пространстве имён контекста или
другого аргумента, до первого использования машины. При раздельной компиляции
включайте одинаковый набор объявлений во все единицы трансляции, где
инстанцируются операции. У каждого состояния обязательны `on_entry` и
`on_exit` с результатом `void`.

Каждый лист задаёт уникальный `static constexpr id` общего целочисленного
типа или типа перечисления. Лист должен допускать конструирование перемещением.
`machine::start<running>(c, 2)` конструирует начальный лист сразу в хранилище.

## Иерархия

В примере можно заменить определение `machine` и добавить действия корня
перед первым запуском:

```cpp
#include <emb/fsm/hfsm.hpp>

// В namespace pump, после определения idle и running:
struct root { int starts = 0; };
using tree = emb::fsm::composite<root, emb::fsm::initial<idle>, running>;
using machine = emb::fsm::hierarchical_state_machine<tree>;

// После определения context:
constexpr void on_entry(root&, context&) {}
constexpr void on_exit(root&, context&) {}
```

У каждого составного узла ровно один начальный ребёнок `initial<...>`.
`machine::start(c)` спускается от корня до начального листа.
`transition_to<S>(args...)` следует тому же правилу для узла `S` и передаёт
аргументы листу. Составные состояния конструируются без аргументов и могут
быть неперемещаемыми.

## События, уведомления и запросы

| Вызов | Обработчик | Результат обработчика |
| --- | --- | --- |
| `dispatch(c, event)` | `on_event(State&, Event const&, Context&)` | Преобразуется в `machine::next_state_type` |
| `notify(c, event)` | `on_notification(State&, Event const&, Context&)` | `void` |
| `query(c, request)` | `on_query(State const&, Query const&, Context const&)` | Значение одного и того же типа для всех обработчиков |

Для каждой операции компилятор выбирает ближайший обработчик на пути от
каждого листа до корня. Если обработчика нет на всём пути, используется общая
перегрузка без аргумента состояния. В плоской машине её ищут сразу после листа.
Вызов недоступен, если хотя бы один лист остался без обработчика или хотя бы
одна подходящая перегрузка возвращает недопустимый тип.

`notify` позволяет изменить данные состояния и контекста без выхода из
состояния и повторного входа. В примере `extend` продлевает работу насоса,
а в `idle` уведомление принимает пустой общий обработчик. Один тип события
можно использовать с `dispatch` и `notify`: каждый вызов ищет перегрузки
только своего обработчика.

`query` принимает `Context const&` и возвращает результат `on_query` по
значению. Тип выводится автоматически. `void`, ссылки и расхождение типов
результата даже при неявной преобразуемости запрещены. Если значение содержит
указатель или представление данных, за срок жизни этих данных отвечает
пользователь.

Только `dispatch` интерпретирует результат как запрос перехода или передачи
события следующему обработчику:

* `return {};` в функции с явным типом результата `machine::next_state_type`
  и `return machine::no_transition();` завершают обработку на месте.
* `return idle{};` и `return machine::transition_to<idle>();` запрашивают переход.
* `return machine::propagate();` в HFSM передаёт событие выше. За последним
  обработчиком распространение завершается без перехода.

Результат хранит `no_transition_t`, опционально для HFSM `propagate_t`,
либо объект листа в `std::variant`. Временный объект целевого листа может
быть создан уже в обработчике. Его перемещение в хранилище происходит позже.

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
| `visit(visitor)` | Вызов с `Leaf const&` для текущего листа; тип результата должен совпадать для всех листьев |

До `start` и после `stop` проверки возвращают `false`, `try_id()` —
`std::nullopt`, `get_if` — `nullptr`. Для `id()` нужен активный лист, для
`get<S>()` — активный `S` (`EMB_PRE`). Хранилище нельзя копировать,
перемещать или напрямую переключать на другое состояние. Для вызова действий
выхода владелец должен вызвать `stop(c)` до разрушения контекста.

Повторный `start`, а также `stop`, `dispatch`, `notify`, `query` и `visit`
на неактивной машине вызывают `EMB_PANIC` и в Release.

Из обработчиков, действий входа и выхода и посетителя `visit` можно вызывать
`query` и `visit`, в том числе рекурсивно. Вложенный `start`, `stop`,
`dispatch` или `notify` с тем же хранилищем вызывает `EMB_PANIC`, даже если
посетитель захватил изменяемую ссылку на контекст. Другими экземплярами
машины можно управлять независимо. Проверка повторного входа использует флаг
в хранилище, в том числе при `query` и `visit`. Доступ из нескольких потоков
или прерываний требует внешней синхронизации.

`emb::fsm::command::read<Channel>(c)` выбирает источник по текущему листу.
`deliver<Channel>(c)` сначала читает команду, затем передаёт событие в
машину. `deliver_all<Channels>(c)` повторяет выбор перед каждым каналом
в порядке списка, поэтому учитывает переходы от предыдущих команд.
