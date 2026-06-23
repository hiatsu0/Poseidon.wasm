// WebAssembly bridge for the Poseidon SQF evaluator.
//
// Exposes the engine's SQF/SQS script evaluator to JavaScript so an Arma: Cold
// War Assault script expression can be evaluated inside a browser. This is the
// Phase 1 "headless core in the browser" proof — pure compute, no graphics/IO.
//
// Part of the experimental web port (see web/README.md). Not a Bohemia product.

#include <string>

#include <emscripten/bind.h>

#include <Evaluator/EvaluatorHost.hpp>

namespace
{
// One persistent host so variables set in one expression survive into the next
// (the browser console can build up state across calls, like the native REPL).
EvaluatorHost& Host()
{
    static EvaluatorHost host(/*verbose*/ false);
    return host;
}

// Evaluate a single SQF expression, e.g. "1 + 2 * 3" or "format [""%1"", 42]".
// Returns the captured stdout/stderr text the evaluator produced.
std::string EvalSqf(const std::string& expr)
{
    EvaluatorRunResult r = Host().EvaluateExpression(expr);
    std::string out = r.stdoutText;
    if (!r.stderrText.empty())
    {
        if (!out.empty() && out.back() != '\n')
            out.push_back('\n');
        out += r.stderrText;
    }
    return out;
}

// Evaluate a multi-line SQS-style script body.
std::string EvalSqs(const std::string& script)
{
    EvaluatorRunResult r = Host().EvaluateInlineSqs(script, "web");
    std::string out = r.stdoutText;
    if (!r.stderrText.empty())
        out += r.stderrText;
    return out;
}
} // namespace

EMSCRIPTEN_BINDINGS(poseidon_evaluator)
{
    emscripten::function("evalSqf", &EvalSqf);
    emscripten::function("evalSqs", &EvalSqs);
}
