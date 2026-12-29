# Contributing to Curves

These standards apply to new and modified first-party C++ code. They describe how we design components, test their
behavior, and maintain the codebase. Existing code does not always meet these standards. Record departures as debt and
repair them in focused changes rather than treating them as precedent.

## Architecture

### Objects and dependency injection

Represent behavior as a graph of objects with explicit dependencies where substitution is needed. Inject a dependency
when its interaction with the consumer needs independent verification, or when a test needs to control its results to
exercise the consumer's contract. Parameterize the consumer on the dependency's type and supply an instance.
Parameterization alone is not dependency injection. Invoke behavior through the supplied instance; do not construct a
substitute locally just because its type is parameterized, stateless, default-constructible, or usable in constant
expressions.

Decide whether an interaction needs verification based on the consumer's contract, not on the complexity of the
operation or whether it has state. Would the consumer still be wrong if it produced the correct result but used the
dependency incorrectly? Do its observable results reliably reveal errors in the arguments it passes, whether and when
it calls the dependency, the order of calls, or the number of calls? Inject the dependency when those properties matter
and cannot be verified adequately through the consumer's observable results. For example, a compiler must validate a
configuration before publishing it, even when the configuration happens to be valid.

Use direct calls, including flat functions, when observable results are sufficient to verify the consumer's contract
and tests do not need to control the operation's results. A unit conversion or an error-message lookup may be such an
operation. The caller must produce the correct value, but the particular call need not be part of its contract.
Mathematical operations and table lookups are not blanket exceptions: a mathematical strategy may need injection if
the consumer is responsible for how it uses that strategy.

Prefer topical objects: types that own a coherent responsibility and the state and operations needed to fulfill it.
Use functors when an injected responsibility naturally consists of a single operation. A functor may be stateless,
but expose its behavior through an instance so that a substitute can have state.

Use instance data and non-static member functions for injected behavior. Do not make an injected operation static
simply because it does not access instance data. Compile-time constants and type metadata are not behavioral state;
they may be static. Follow external API requirements when an instance interface is not possible.

Assemble the concrete dependency graph at a composition root. Individual components should not choose their own
concrete implementations of dependencies that require injection. Do not introduce default template type parameters
outside composition roots or non-hidden friends without prior discussion, justification, and explicit agreement.

Distinguish behavioral objects from the values they operate on. Construct values directly. When a value acquires
compound behavior and dependencies, consider separating that behavior into an injected object that operates on the
value. Do not introduce a factory solely to compensate for mixing these responsibilities.

Keep dependency injection separate from the choice of mathematical precision or other value types. Do not add artificial
behavioral dependencies to simple mathematical types such as `fixed_t` and `jet_t` when their behavior is trivial to
exercise directly. Apply the same interaction criteria to mathematical components as to other dependencies.
Ordinary arithmetic, language operations, and standard-library-like utilities do not require artificial injection seams.

## Testing

### Isolation and integration

Test each component in isolation with test doubles for its injected dependencies. Verify the consumer's own contract,
including required interactions with those dependencies and how it handles their results. Do not rely on a real
dependency's behavior to expose an interaction error that the test should detect independently.

Direct calls to operations that do not need substitution are compatible with isolation testing. Verify the consumer's
observable results rather than checking calls that are not part of its contract. Test those operations directly when
they have their own contract. Extracting a computation into a named function does not turn an isolation test into an
integration test.

Keep sociable tests, which exercise real collaborating components together, in integration tests. Every subsystem
should have end-to-end integration coverage. Integration coverage does not replace direct coverage of the individual
components. New or modified behavior requires direct tests. Aim for complete behavioral coverage by inspection. Report
any meaningful path that remains untested, including why it was left out.

Prefer `static_assert` when it naturally expresses the test, without changing the design just to make the test possible.

### Fixtures

Inspect nearby tests before writing new ones, especially their gmock conventions. Use gtest fixtures and prefer `TEST_F`
to `TEST`. Keep test-specific types, aliases, constants, helpers, mock instances, and shared initialization inside the
fixture that owns them. Avoid namespace-scope test definitions except when the framework requires them or there is a
specific reason to share them across fixtures.

Favor one assertion per test unless splitting the test would make it materially worse. Prefer parameterized tests to
loops over test cases. Arrange tests in increasing order of complexity and specificity so they describe the behavior
of the component as a coherent story.

Unit tests should normally complete within 10 ms. Use boundary-value analysis and equivalence classes to reduce the
number of cases without losing meaningful coverage. Move inherently slower behavior to integration tests.

Parameterize tests on typed cases, not integer indices into case tables. Define the case type and an unsized array of
cases in the anonymous namespace and register the cases with `ValuesIn()`. These declarations are intentional
exceptions to the fixture-local preference. Prefer `TestWithParam<test_case_t>`, or use
`WithParamInterface<test_case_t>` when extending an existing fixture.

```cpp
struct test_case_t
{
    int_t input;
    int_t expected;
};

struct test_fixture_t : TestWithParam<test_case_t>
{};

test_case_t const test_cases[] = {{3, 6}, {5, 10}};
INSTANTIATE_TEST_SUITE_P(cases, test_fixture_t, ValuesIn(test_cases));
```

### Google Mock and compile-time dependency injection

Prefer gmock to hand-written doubles that record calls, count invocations, track order, or provide configurable results.
A small stub may be sufficient for a dependency with no interaction contract. Do not build a separate expectation
framework in a test double.

A gmock object does not need to be the type injected into a production component. For compile-time dependency injection,
use a small adapter when the mock cannot directly satisfy the dependency's interface or ownership requirements. The
adapter is an ordinary object that forwards calls to a mock instance owned by the fixture. The component receives the
adapter instead of the production dependency.

The following excerpt from `src/crv/pipeline/orchestrator_test.cpp` shows the timer adapter. The other fixture
definitions are omitted here; see the source for the complete example.

```cpp
struct mock_timer_t
{
    virtual ~mock_timer_t() = default;
    MOCK_METHOD(timer_result_t, call, (timestamp_t), (noexcept));
};
StrictMock<mock_timer_t> mock_timer;

struct timer_t
{
    using duration_t = orchestrator_test_t::duration_t;
    using timestamp_t = orchestrator_test_t::timestamp_t;
    using status_t = timer_status_t;
    using result_t = timer_result_t;

    mock_timer_t* mock = nullptr;
    auto operator()(timestamp_t timestamp) noexcept -> result_t { return mock->call(timestamp); }
};
```

The fixture supplies `timer_t` as the timer template argument of `orchestrator_t` and initializes the timer instance
with `timer_t{&mock_timer}`. The adapter exposes the aliases and call operator required by the orchestrator, while the
mock owns the expectations. The fixture creates the mock before constructing the objects that reference it and keeps the
mock alive for their entire lifetime.

An expectation such as the following controls the result of the timer operation and verifies the argument passed to it:

```cpp
EXPECT_CALL(mock_timer, call(timestamp))
    .WillOnce(Return(timer_t::result_t{.duration = duration, .status = timer_t::status_t::ready}));
```

Keep adapters thin. Match the dependency's required interface, including its qualifiers and associated types, and
forward the calls to the mock. Do not reproduce production logic or maintain a second record of calls in the adapter.
Use instance members rather than static mock pointers, so each test owns its state and does not need to reset global
state. Production code does not need a virtual interface merely to support gmock.

Name mock types and instances for the dependency they replace. Use `mock_` as a prefix, not a suffix or a generic name
such as `delegates`. Give mock types used with `StrictMock` a virtual destructor. When a fixture owns one instance of a
mock type, declare the instance immediately after the mock type. Do not add `.Times(n)` to `StrictMock` expectations;
express the expected interactions with `EXPECT_CALL` and actions such as `WillOnce`. Use ordered expectations when
order is part of the component's contract.

## C++ and numeric types

Build with `set(CMAKE_CXX_STANDARD 26)` and assume C++26 semantics. For example, left shifts of negative signed values
are well-defined in the language; the shift count must still be valid.

Use named C++ casts. Do not use C-style casts, including when explicitly discarding a value.

Use named types and semantic aliases when the intended type is known. Treat `decltype` as a last resort, reserved for
cases where the language prevents naming the intended type directly or where the alternative is substantially more
unwieldy. Do not use `decltype` to work around unnecessarily inaccessible type declarations. Make types nameable when
they participate in a public interface.

Prefer named structs over tuples when representing a fixed collection of semantically distinct fields. Use tuples when
positional representation or generic manipulation of heterogeneous elements is intrinsic to the operation. Do not
choose a tuple solely to avoid defining a named aggregate or its equality operator.

Use the numeric type vocabulary in `<crv/lib.hpp>`. Avoid bare `int` unless an API requires it; prefer `int_t`.
Do not include `<cstdint>` just to obtain types already provided by `<crv/lib.hpp>`.

Do not hardcode floating-point types. Parameterize them when practical so that a different precision, including
`float128` where supported, can be substituted. When precision is unspecified, define a local semantic alias, such as
`using scalar_t = float_t;`, that resolves to `crv::float_t`. Use that alias throughout the component and use the
corresponding alias in its tests. The current definition of `crv::float_t` as `float64_t` is a project choice, not a
requirement of every consumer.

Use `float32_t` or `float64_t` when a particular representation matters. Prefer to restrict `float32_t` to GPU
boundaries and GPU-adjacent code, including tests of that code. Use it elsewhere only with a strong reason that a wider
type cannot satisfy, and state that reason where it is used. For example, a test of summation accuracy may use
`float32_t` because its rounding error becomes observable within a practical number of additions, while `float64_t`
would hide the behavior under test. Avoid spelling built-in floating-point types directly when the project provides
the corresponding alias.

Preserve the NaN and infinity semantics required by checked floating-point operations. Do not enable incompatible
floating-point modes such as `-ffast-math` or `-ffinite-math-only`.

## Naming, namespaces, and formatting

Use the `_t` suffix for type names. Use the `t_` prefix only when redeclaring a template parameter in a class body would
otherwise cause a name collision. Do not redeclare template parameters unless necessary.

Reserve the name `construct` for a static member function that constructs its own type, such as
`input_affine_t::construct()`. It may return the instance inside an expected result or a smart pointer. An object that
makes instances of other types, such as a factory, uses `create`.

Define named class, struct, union, and enum types separately from their instance declarations. Do not define a type
inline in a member or variable declaration. This applies to test fixtures and stubs as well as production code. Keep
nested types in the scope that owns them, and reuse a named type when multiple members have the same intended type.

Organize code into appropriate namespaces, nested within at least `crv` where possible. Place tests in the namespace of
the component under test and give test-local definitions internal linkage with an anonymous namespace. Prefer
unqualified names when normal lookup resolves the intended declaration. Qualify a name only when required for lookup or
disambiguation. Local aliases such as `using type_t = type_t<...>;` are acceptable.

Omit `typename` in outermost using-declaration definitions where C++26 permits it. Presume moves are nothrow; do not
condition `noexcept` on nothrow move construction.

Wrap code at 120 columns and format modified C++ files with the repository's clang-format configuration.

Use braces around the body of `if`, `else`, `for`, `while`, and `do` unless the entire statement, including its body,
fits on one line. Any body that requires a line break requires braces. This includes a wrapped `return`, and a control
statement nested in another, so each loop in a multi-line nest has its own braces.

## Includes

Every first-party header includes `<crv/lib.hpp>`, whether it directly uses a declaration from that header or not.
The foundational header itself is exempt. Keep includes in one block. Use angle brackets except for the paired local
header of a source file or its tests. Follow include-what-you-use (IWYU), treating the paired header's includes as part
of the module. Do not repeat them in the source file.

## Comments and documentation

Add a terse description of each type and function unless its purpose is obvious. Brief comments use lowercase telegram
style, with the type or function as the implied subject. Begin with a verb phrase, such as `opens the file`, rather
than a command such as `open the file`.

For longer comments, start with a brief summary, then use a blank comment line followed by normal prose:

```cpp
// terse lower-case summary
//
// Normal prose follows here.
```

Omit the Doxygen `\brief` command except for useful file-level briefs. Document the principal type when a module
contains one. Use a file-level brief mainly when the module contains several significant types or functions.

Keep comments and documentation concrete and readable, aiming for a grade 10–12 reading level. Explain why a design
exists and what assumptions it depends on. Preserve technical detail; improve the explanation rather than removing
important information.

## Enum dispatch

Validate external enum values at admission. Use exhaustive switches without a default for trusted enums. Where control flow requires it, follow the switch with std::unreachable(). Rely on compiler warnings to detect missing cases.

## Failure handling

Fail loudly rather than returning a plausible but incorrect result. Preserve errors as they cross component boundaries
and make failures visible to the caller. Do not silently replace invalid results with placeholder data, substitute a
function with different semantics, or present stale output as current.

A fallback is acceptable only when it is intentional and clearly reported. Make degraded behavior observable through
an explicit result, warning, or visible indication appropriate to the boundary. If the requested operation cannot
succeed and no disclosed fallback is available, return or report a clear failure. Design for debugging rather than
cosmetic stability.

Throw when a hosted operation fails and cannot continue. Derive exceptions from std::runtime_error, keep structured diagnostics separate from exception objects, and provide useful what() messages.

Use explicit results for recoverable outcomes and normal control flow, not merely to propagate failure. Catch specific exceptions at boundaries that handle them.

Kernel code must not throw.

## Scope of changes

Keep changes small and focused on a single topic. Separate structural refactors from new features where practical.
Document intentional compromises, including why they exist and what would allow their removal. A temporary exception
should not become an undocumented architectural rule.

## Commit format

Use the public Conventional Commits specification.
