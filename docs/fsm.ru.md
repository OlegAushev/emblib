# FSM и HFSM: контекстная и функциональная модели

У плоских и иерархических машин `emb::fsm` есть две модели исполнения:

| Модель | Плоская машина | Иерархическая машина | Шаг |
| --- | --- | --- | --- |
| Контекстная | `finite_state_machine<StateList>` | `hierarchical_state_machine<Hierarchy>` | `machine::dispatch(ctx, event)` |
| Функциональная | `functional_state_machine<StateList>` | `functional_hierarchical_state_machine<Hierarchy>` | `machine::update(state, input)` |

Машина предоставляет статические операции. Каждый экземпляр хранит активные
состояния в своём объекте `machine::state_type`. Машина не выделяет память
в куче. Даже при одинаковом списке состояний или иерархии у двух моделей
разные типы хранилища: выполнить `update` на хранилище контекстной машины
нельзя.

В обеих моделях каждый лист задаёт уникальный `static constexpr id` общего
целочисленного типа или типа перечисления. Лист должен допускать конструирование
перемещением.

## Функциональная модель

Свободная функция `update(State const&, Input const&)` вычисляет реакцию
по текущему состоянию и входным данным. `machine::update(state, input)`
применяет переход к хранилищу на месте и возвращает выходное значение.
Входом может быть отдельная команда или снимок сигналов за один такт.

Например, команда `arm` задаёт длительность таймера, а на каждом такте
`tick` машина возвращает оставшееся время:

```cpp
#include <emb/fsm/fsm.hpp>

namespace timer {

struct idle {
  static constexpr int id = 0;
};
struct running {
  static constexpr int id = 1;
  unsigned remaining;
};
struct arm { unsigned duration; };
struct tick { unsigned elapsed; };

using machine = emb::fsm::functional_state_machine<emb::typelist<idle, running>>;
using reaction = machine::reaction<unsigned>;

constexpr machine::reaction<void> update(arm const& in)
{
  if (in.duration == 0) return idle{};
  return running{in.duration};
}

constexpr reaction update(idle const&, tick const&)
{
  return {{}, 0};
}

constexpr reaction update(running const& s, tick const& in)
{
  if (in.elapsed >= s.remaining) return {idle{}, 0};
  if (in.elapsed == 0) return {{}, s.remaining};
  auto const remaining = s.remaining - in.elapsed;
  return {running{remaining}, remaining};
}

static_assert([] {
  machine::state_type state;
  machine::start<idle>(state);
  machine::update(state, arm{5});
  if (machine::update(state, tick{2}) != 3) return false;
  if (state.get<running>().remaining != 3) return false;
  if (machine::update(state, tick{3}) != 0 || !state.is<idle>()) return false;
  machine::stop(state);
  return !state.active();
}());

} // namespace timer
```

Машина находит обработчики через ADL. Для каждого типа входа должен быть
обработчик на каждом пути. В плоской машине при отсутствии `update(leaf, input)`
вызывается общий обработчик `update(input)`. Объявляйте его в пространстве
имён входного типа. В примере `update(arm const&)` работает для обоих листьев.

`start(state, idle{})`, `start<running>(state, 5u)` и `stop(state)` работают
напрямую с хранилищем. `state_of`, `on_entry`, `on_exit` и признаки действий
не используются. Данные нового листа задаются при запуске или в переходе.
Самопереход `running{remaining}` пересоздаёт лист. Пустой переход при
`elapsed == 0` сохраняет существующий объект.

Для HFSM подключите `<emb/fsm/hfsm.hpp>` и замените объявление `machine`
в примере:

```cpp
struct root {};
using tree = emb::fsm::composite<root, emb::fsm::initial<idle>, running>;
using machine = emb::fsm::functional_hierarchical_state_machine<tree>;
```

Теперь `machine::start(state)` выбирает начальный лист `idle`. Если у листа
нет подходящего `update` или он вернул `machine::propagate()`, машина
продолжает поиск у родителя и после корня проверяет `update(input)`.
Составные состояния создаются без аргументов и сохраняют свои данные,
пока остаются активными. Обработчики получают их по `const&`.

## Контекстная модель

Тип контекста выводится при вызове. Каждый контекст владеет своим
`machine::state_type` и предоставляет его через `state_of`.

### Плоская машина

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

`machine::start<running>(c, 2)` конструирует начальный лист сразу в хранилище.

### Иерархия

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

## Результат `dispatch` и `update`

Если обработчики возвращают только переход, `dispatch` и `update` возвращают
`void`. В обеих моделях `machine::reaction<void>` — синоним
`machine::next_state_type`. В этом случае каждый результат должен неявно
преобразовываться в `machine::next_state_type`:

* `return {};` в функции с явным типом результата `machine::next_state_type`
  и `return machine::no_transition();` завершают обработку на месте.
* `return idle{};` и `return machine::transition_to<idle>();` запрашивают переход.
* `return machine::propagate();` в HFSM передаёт вход выше. За последним
  обработчиком распространение завершается без перехода.

`machine::next_state_type` хранит `no_transition_t`, для HFSM также `propagate_t`,
либо объект листа в `std::variant`. Временный объект целевого листа может
быть создан уже в обработчике. Его перемещение в хранилище происходит позже.

Чтобы передать выходное значение вызывающему коду, верните из обработчика
`machine::reaction<Output>`, где `Output` отличен от `void`. Это агрегат
с полями `machine::next_state_type transition` и `Output output`. Машина
возвращает `output` по значению после выполнения перехода, в том числе
действий выхода и входа в контекстной модели. При отсутствии перехода
выходное значение также возвращается.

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
и типа события. Для `update` достаточно машины и типа входа. Если хотя бы
одна перегрузка возвращает реакцию с выходным значением, все найденные
перегрузки должны возвращать `machine::reaction<Output>` с тем же типом
`Output`. Проверяются также составные состояния и общий обработчик, даже
если их перекрывают обработчики листьев. При смешении двух вариантов или
разных типов `Output` вызов не проходит проверку ограничений.

Выходное значение должно иметь объектный тип, допускающий конструирование
перемещением.
Конструктор по умолчанию, копирование и присваивание не требуются. Если `output`
содержит ссылки или указатели на покидаемые состояния, при переходе они
теряют силу.

`reaction` — шаблон-псевдоним. Если вспомогательная функция принимает
`machine::reaction<T> const&`, компилятор не выводит `T` из этого параметра.
Укажите `T` явно или примите реакцию целиком через `auto const&`.

В HFSM `return {machine::propagate(), output};` передаёт вход выше.
Если найден следующий обработчик, его реакция целиком заменяет предыдущую.
Если выше обработчиков нет, машина возвращает `output` последнего
вызванного обработчика без перехода.

## Порядок перехода и доступ к состояниям

1. Обработчики вычисляют реакцию.
2. В контекстной модели `on_exit` вызывается от листа вверх до общего предка,
   исключая его. Все действия выхода видят полный старый путь.
3. Покидаемые объекты разрушаются снизу вверх.
4. Новые объекты создаются в хранилище сверху вниз.
5. В контекстной модели `on_entry` вызывается сверху вниз. Все действия
   входа видят полный новый путь.

Общие предки сохраняют свои данные и адреса. При самопереходе лист
пересоздаётся. Переход на активного предка выбирает его начальный лист.
Ссылки и указатели на покидаемые состояния теряют силу при разрушении.

| Запрос к `state_of(c)` или `state` | Результат |
| --- | --- |
| `active()` | Есть активный лист |
| `id()`, `try_id()` | Идентификатор листа; `try_id()` возвращает `std::optional` |
| `is<S>()`, `is_any_of<S, T, ...>()` | Принадлежность пути, включая составные состояния; для `is_any_of` нужны хотя бы два разных типа без повторов |
| `get<S>()`, `get_if<S>()` | Ссылка или указатель на объект состояния |
| `visit(visitor)` | Вызов для текущего листа; тип результата должен совпадать для всех листьев |
| `for_each_active(visitor)` | По одному вызову для каждого состояния от корня до активного листа включительно. В плоской машине — один вызов для листа |
| `fold_active(init, f)` | Левая свёртка от корня до активного листа включительно. Возвращает результат того же типа, что и `init` |

В функциональной модели `get`, `get_if` и все три метода обхода дают доступ
к состояниям только для чтения, даже через изменяемое хранилище. В контекстной
модели константность состояний соответствует константности хранилища.
Например, перед переходом в аварийное состояние можно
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

Повторный `start`, а также `dispatch`, `update`, `stop`, `visit`, `for_each_active`
и `fold_active` на неактивной машине вызывают `EMB_PANIC` и в Release.

`visit`, `for_each_active` и `fold_active` можно вызывать из обработчиков
и вкладывать друг в друга. Защита от повторного входа действует на протяжении
всего шага и каждого обхода. Вложенный вызов `start`, `stop`, `dispatch` или
`update` с тем же хранилищем вызывает `EMB_PANIC`, даже если посетитель
захватил изменяемую ссылку на него. Другими экземплярами машины можно управлять
независимо. Доступ из нескольких потоков или прерываний требует внешней
синхронизации.

`emb::fsm::command::read<Channel>(c)` выбирает источник по текущему листу.
`deliver<Channel>(c)` сначала читает команду, затем передаёт событие в
машину. `deliver_all<Channels>(c)` повторяет выбор перед каждым каналом
в порядке списка, поэтому учитывает переходы от предыдущих команд. Обе функции
доставки игнорируют возвращаемые значения `dispatch`.
