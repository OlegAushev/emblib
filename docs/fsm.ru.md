# FSM и HFSM: контекстная и функциональная модели

У плоских и иерархических машин `emb::fsm` есть две модели исполнения:

| Модель | Плоская машина | Иерархическая машина | Шаг |
| --- | --- | --- | --- |
| Контекстная | `finite_state_machine<StateList>` | `hierarchical_state_machine<Hierarchy>` | `machine::process(ctx, input)` |
| Функциональная | `functional_state_machine<StateList>` | `functional_hierarchical_state_machine<Hierarchy>` | `machine::process(state, input)` |

В обеих моделях `start` запускает машину, `process` обрабатывает входные данные
(`input`), а `stop` останавливает машину. Входом может быть отдельное событие,
команда или снимок сигналов за один такт. За один вызов `process` машина
передаёт обработчикам один объект по `Input const&`.

Обработчик `react` вычисляет реакцию (`reaction`). Машина выполняет запрошенный
переход (`transition`) и возвращает выходное значение (`output`), если оно есть.
Если обработчики возвращают только переход, результат `process` — `void`.

Операции машины статические. Каждый экземпляр хранит активные состояния в своём
объекте `machine::state_type`. Машина не выделяет память в куче. Даже при
одинаковом списке состояний или иерархии у двух моделей разные типы хранилища.
При запуске плоской машины начальный лист указывают явно. В HFSM вызов
`start(ctx)` или `start(state)` выбирает начальный лист по иерархии, если
его можно сконструировать без аргументов.

В обеих моделях каждый лист задаёт уникальный `static constexpr id` общего
целочисленного типа или типа перечисления. Лист должен допускать конструирование
перемещением.

## Функциональная модель

В `machine::process(state, input)` первый аргумент — ссылка на хранилище
`machine::state_type`. Свободная функция `react(State const&, Input const&)`
получает текущее состояние и входные данные только для чтения. Состояние
в хранилище заменяет сама машина при выполнении перехода.

Например, команда `arm` задаёт длительность таймера. На каждом такте машина
получает снимок `sample` с прошедшим временем и уровнем сигнала сброса.
В ответ она возвращает оставшееся время:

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
struct sample {
  unsigned elapsed;
  bool reset;
};

using machine = emb::fsm::functional_state_machine<emb::typelist<idle, running>>;
using reaction = machine::reaction<unsigned>;

constexpr machine::reaction<void> react(arm const& input)
{
  if (input.duration == 0) return idle{};
  return running{input.duration};
}

constexpr reaction react(idle const&, sample const&)
{
  return {{}, 0};
}

constexpr reaction react(running const& s, sample const& input)
{
  if (input.reset || input.elapsed >= s.remaining) return {idle{}, 0};
  if (input.elapsed == 0) return {{}, s.remaining};
  auto const remaining = s.remaining - input.elapsed;
  return {running{remaining}, remaining};
}

static_assert([] {
  machine::state_type state;
  machine::start<idle>(state);
  machine::process(state, arm{5});
  if (machine::process(state, sample{2, false}) != 3) return false;
  if (state.get<running>().remaining != 3) return false;
  if (machine::process(state, sample{1, true}) != 0) return false;
  if (!state.is<idle>()) return false;
  machine::stop(state);
  return !state.active();
}());

} // namespace timer
```

Машина находит обработчики через ADL. Для каждого типа входа должен быть
обработчик на каждом пути. В плоской машине при отсутствии `react(leaf, input)`
вызывается общий обработчик `react(Input const&)`. Объявляйте его в пространстве
имён входного типа. В примере `react(arm const&)` работает для обоих листьев.

`start(state, idle{})`, `start<running>(state, 5u)` и `stop(state)` работают
напрямую с хранилищем. `state_of`, `enter`, `leave` и признаки действий
не используются. Данные нового листа задаются при запуске или в переходе.
Самопереход `running{remaining}` пересоздаёт лист. Пустой переход при
`elapsed == 0` и `reset == false` сохраняет существующий объект.

Для HFSM подключите `<emb/fsm/hfsm.hpp>` и замените объявление `machine`
в примере:

```cpp
struct root {};
using tree = emb::fsm::composite<root, emb::fsm::initial<idle>, running>;
using machine = emb::fsm::functional_hierarchical_state_machine<tree>;
```

Теперь `machine::start(state)` выбирает начальный лист `idle`. Если у листа
нет подходящего `react` или он вернул `machine::propagate()`, машина
продолжает поиск у родителя и после корня проверяет `react(input)`.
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

constexpr void enter(running&, context& c) { c.enabled = true; }
constexpr void leave(running&, context& c) { c.enabled = false; }

constexpr next react(run const& input, context&)
{
  if (input.ticks <= 0) return {};
  return machine::transition_to<running>(input.ticks);
}

constexpr next react(idle&, tick const&, context&) { return {}; }
constexpr next react(running& s, tick const&, context&)
{
  if (--s.remaining == 0) return idle{};
  return {};
}

static_assert([] {
  context c;
  machine::start(c, idle{});
  machine::process(c, run{2});
  machine::process(c, tick{});
  if (!c.enabled || state_of(c).get<running>().remaining != 1) return false;
  machine::process(c, tick{});
  if (c.enabled || !state_of(c).is<idle>()) return false;
  machine::stop(c);
  return !state_of(c).active();
}());

} // namespace pump
```

В `start`, `process` и `stop` контекст передаётся первым. В обработчиках
`enter`, `react` и `leave` он всегда последний. Обработчик состояния
`react(State&, Input const&, Context&)` может изменять состояние и контекст.
Общий обработчик `react(Input const&, Context&)` получает входные данные
и контекст. В примере он обрабатывает команду `run`, а для события `tick`
у каждого листа есть своя перегрузка.

Если обе модели используют одно пространство имён, учитывайте, что
`react(input, ctx)` и `react(state, input)` принимают по два аргумента.
Указывайте типы параметров или ограничивайте шаблоны, чтобы ADL не выбрал
слишком общую перегрузку для другой модели.

Обе перегрузки `state_of` возвращают ссылку на одно хранилище. Все функции
машина находит через ADL. Объявите их в пространстве имён контекста или
другого аргумента, до первого использования машины. При раздельной компиляции
включайте одинаковый набор объявлений во все единицы трансляции, где
инстанцируются операции.

По умолчанию каждому состоянию нужны действие входа (*entry action*)
`void enter(State&, Context&)` и действие выхода (*exit action*)
`void leave(State&, Context&)`. В типе состояния можно объявить два независимых
признака типа `static constexpr bool`: `has_entry_action` для входа и
`has_exit_action` для выхода. Если признак не указан, его значение равно `true`.

При `false` машина пропускает действие. Если для этого состояния и контекста
есть подходящая перегрузка, в том числе шаблонная, компилятор выдаст ошибку.
При вызове `start`, `process` или `stop` проверяются все листовые и составные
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
constexpr void enter(root&, context& c) { c.enabled = false; }
```

У каждого составного узла ровно один начальный ребёнок `initial<...>`.
`machine::start(c)` спускается от корня до начального листа.
`transition_to<S>(args...)` следует тому же правилу для узла `S` и передаёт
аргументы листу. Составные состояния конструируются без аргументов и могут
быть неперемещаемыми.

Для `process(c, input)` компилятор выбирает ближайший обработчик для каждого
листа. При отсутствии `react(s, input, c)` поиск продолжается у родителя,
после корня — у `react(input, c)`. В плоской машине после листа сразу
проверяется общий обработчик. Каждый путь должен иметь обработчик для
данного типа входа.

## Реакция обработчика и результат `process`

В обеих моделях `machine::reaction<void>` — синоним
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
В HFSM тот же тип доступен как `emb::fsm::next_state_t<Tree>`. Его можно
использовать в объявлениях обработчиков до полного определения состояний
и контекста.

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

constexpr machine::reaction<int> react(idle&, cancel const&, context&)
{
  return {{}, 0};
}

constexpr machine::reaction<int> react(running& s, cancel const&, context&)
{
  return {.transition = idle{}, .output = s.remaining};
}

static_assert([] {
  context c;
  machine::start(c, idle{});
  machine::process(c, run{3});
  machine::process(c, tick{});
  auto remaining = machine::process(c, cancel{});
  if (remaining != 2 || c.enabled || !state_of(c).is<idle>()) return false;
  if (machine::process(c, cancel{}) != 0) return false;
  machine::stop(c);
  return true;
}());

} // namespace pump
```

Тип результата `process` выводится отдельно для каждой машины и типа входа.
В контекстной модели он также зависит от типа контекста. Если хотя бы одна
перегрузка возвращает реакцию с выходным значением, все найденные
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

1. Обработчики `react` вычисляют реакцию.
2. В контекстной модели `leave` вызывается от листа вверх до общего предка,
   исключая его. Все действия выхода видят полный старый путь.
3. Покидаемые объекты разрушаются снизу вверх.
4. Новые объекты создаются в хранилище сверху вниз.
5. В контекстной модели `enter` вызывается сверху вниз. Все действия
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

Повторный `start`, а также `process`, `stop`, `visit`, `for_each_active`
и `fold_active` на неактивной машине вызывают `EMB_PANIC` и в Release.

`visit`, `for_each_active` и `fold_active` можно вызывать из обработчиков
и вкладывать друг в друга. Защита от повторного входа действует на протяжении
всего шага и каждого обхода. Вложенный вызов `start`, `process` или `stop`
с тем же хранилищем вызывает `EMB_PANIC`, даже если посетитель
захватил изменяемую ссылку на него. Другими экземплярами машины можно управлять
независимо. Доступ из нескольких потоков или прерываний требует внешней
синхронизации.

`emb::fsm::command::read<Channel>(c)` выбирает источник по текущему листу.
`deliver<Channel>(c)` сначала читает команду, затем вызывает
`machine::process(c, event)` для события, которое она содержит.
`emb::fsm::command::processor_of<Context, Channel>` проверяет, что машина
может обработать каждое возможное событие канала.
`deliver_all<Channels>(c)` повторяет выбор перед каждым каналом
в порядке списка, поэтому учитывает переходы от предыдущих команд. Обе функции
доставки игнорируют возвращаемые значения `process`.
