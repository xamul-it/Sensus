#!/bin/sh
# Run the kit tests with the existing Radio Lab virtualenv and a virtual display.
set -eu
app_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
py="$app_dir/../AndroidAutoPlus-RadioLab/.venv/bin/python"
[ -x "$py" ] || { printf '%s\n' 'Virtualenv Python not found.' >&2; exit 1; }
"$py" -c 'import PySide6, unicorn, glfw'
command -v xvfb-run >/dev/null
wrapper_dir=$(mktemp -d "${TMPDIR:-/tmp}/sensus-test.XXXXXX")
trap 'rm -rf "$wrapper_dir"' EXIT HUP INT TERM
cat > "$wrapper_dir/uv" <<'WRAPPER'
#!/bin/sh
if [ "$1" = run ] && [ "$2" = --script ]; then
    shift 2
    exec "$SENSUS_TEST_PYTHON" "$@"
fi
printf '%s\n' 'Unexpected uv invocation' >&2
exit 1
WRAPPER
chmod +x "$wrapper_dir/uv"
cd "$app_dir"
make
export SENSUS_TEST_PYTHON="$py"
export PATH="$wrapper_dir:$PATH"
export KIT="$app_dir/kit"
if xvfb-run -a "$py" tests/run.py build/pkg build/test "$@" > build/learn-test-results.txt 2>&1; then
    cat build/learn-test-results.txt
else
    cat build/learn-test-results.txt
    exit 1
fi
