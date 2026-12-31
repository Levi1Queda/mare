#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

# Isola o compositor e os clientes da sessão de login.
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET SWAYSOCK MARE_TEST_DUAL MARE_TEST_HOTPLUG MARE_TEST_NO_OUTPUTS
unset XKB_DEFAULT_RULES XKB_DEFAULT_MODEL XKB_DEFAULT_LAYOUT XKB_DEFAULT_VARIANT XKB_DEFAULT_OPTIONS
case ${1:-} in
    dual|clip|popup) export MARE_TEST_DUAL=1 ;;
    hotplug|focus-hotplug|batch-hotplug) export MARE_TEST_DUAL=1 MARE_TEST_HOTPLUG=1 ;;
    cold-bar) export MARE_TEST_NO_OUTPUTS=1 ;;
esac
export MAREBAR=
runtime=$(mktemp -d /tmp/mare.XXXXXXXX)
export XDG_RUNTIME_DIR="$runtime"
session_env=()
program=()
if [[ ${1:-} == hotplug || ${1:-} == cold-bar || ${1:-} == session ]]; then
    export MAREBAR="${TEST_BAR:-build/test-bar}"
    mkfifo "$runtime/queries" "$runtime/replies"
    exec 7<>"$runtime/queries" 8<>"$runtime/replies"
fi
if [[ ${1:-} == session ]]; then
    export MARE_TEST_BAR="$(realpath "$MAREBAR")"
    export MAREBAR="$runtime/bar"
    cat >"$MAREBAR" <<'EOF'
#!/bin/sh
printf '%s\n' "$$" > "$XDG_RUNTIME_DIR/bar.pid"
exec "$MARE_TEST_BAR"
EOF
    chmod +x "$MAREBAR"
    session_env=("PATH=$runtime")
    program=("$runtime/missing-client")
fi
pids=()
cleanup() {
    if (( $? != 0 )) && [[ -f $runtime/foot.log ]]; then cat "$runtime/foot.log" >&2; fi
    kill "${pids[@]}" 2>/dev/null || true
    wait
    cat "$runtime/log" >&2
    rm -rf "$runtime"
}
trap cleanup EXIT
trap 'exit 1' INT TERM

coproc SWC { exec env "${session_env[@]}" "${HEADLESS:-./build/headless}" "${program[@]}" 2>"$runtime/log"; }
server=$SWC_PID
pids+=("$server")
for _ in {1..60}; do
    for socket in "$runtime"/wayland-*; do
        if [[ -S $socket ]]; then
            export WAYLAND_DISPLAY=${socket##*/}
            break 2
        fi
    done
    sleep .05
done
: "${WAYLAND_DISPLAY:?mare não criou o socket}"

window() {
    foot -c /dev/null --app-id="${2:-foot}" -o "colors-dark.background=$1" -o resize-by-cells=no \
        sleep 60 >>"$runtime/foot.log" 2>&1 &
    pids+=("$!")
}

send() { printf '%s' "$1" >&"${SWC[1]}"; }

# Wait for client commits, frames and drag timers without a fixed delay.
expect_reply() {
    local reply
    for _ in {1..40}; do
        send "$1"
        read -r -t 2 reply <&"${SWC[0]}"
        [[ $reply == "$2" ]] && return 0
        sleep .05
    done
    echo "$1: expected [$2], got [$reply]" >&2
    exit 1
}

expect() { expect_reply "${3:-?}" "$1 $2"; }
strip() { expect_reply w "$1"; }

finish() {
    send E
    for _ in {1..60}; do
        kill -0 "$server" 2>/dev/null || break
        sleep .05
    done
    if kill -0 "$server" 2>/dev/null; then
        echo "Super+Shift+E não encerrou o compositor" >&2
        exit 1
    fi
    wait "$server"
}

red=ff0000 green=00ff00 blue=0000ff
workspace() { expect_reply h "$1"; }

# Active workspace numbers (largest first, zero for absent outputs),
# then the last focused column and total received via MARE_COLUMNS.
bar() {
    local reply
    for _ in {1..40}; do
        printf '?' >&7
        read -r -t 2 reply <&8
        [[ $reply == "$1" ]] && return 0
        sleep .05
    done
    echo "bar: expected [$1], got [$reply]" >&2
    exit 1
}

finish_bar() {
    local reply
    printf '!' >&7
    read -r -t 2 reply <&8
    [[ $reply == done ]]
}

if [[ ${1:-} == session ]]; then
    fifo="$runtime/mare-$server.fifo"
    bar '1 0 0 0'
    first_bar=$(<"$runtime/bar.pid")
    kill -KILL "$first_bar"
    for _ in {1..40}; do
        [[ ! -e $fifo ]] && break
        sleep .05
    done
    [[ ! -e $fifo ]]
    window "$red" first
    expect_reply k first
    send nM2
    expect_reply k none
    send 1
    expect_reply k first
    send G
    bar '1 0 1 1'
    [[ $(<"$runtime/bar.pid") != "$first_bar" && -p $fifo ]]
    window "$green" second
    expect_reply k second
    send '['
    bar '1 0 1 2'
    # B changes focus repeatedly in one dispatch, ending on the second tile.
    send B
    read -r -t 2 focus_timing <&"${SWC[0]}"
    bar '1 0 2 2'
    for program_name in "$runtime/missing-client" foot fuzzel; do
        grep -Fq "$program_name: " "$runtime/log"
    done
    kill -TERM "$server"
    wait "$server"
    [[ ! -e $fifo && ! -e $runtime/$WAYLAND_DISPLAY && ! -e $runtime/$WAYLAND_DISPLAY.lock ]]
    echo "OK — falhas de clientes, recuperação da barra e saída por SIGTERM"
    exit
fi
if [[ ${1:-} == popup ]]; then
    "${TEST_POPUP:-build/test-popup}" &
    pids+=("$!")
    workspace '2 a1 popup-review*'
    send m
    menu="$red/popup-review $red/popup-review $red/popup-review $green/popup-review 000000/- 000000/-"
    expect_reply V "$menu"
    expect_reply S "$menu"
    finish
    echo "OK — menu XDG permanece visível e clicável na divisa das telas"
    exit
fi
if [[ ${1:-} == clients ]]; then
    timeout 8s "${TEST_POPUP:-build/test-popup}" requests
    window "$red" first
    expect_reply k first
    "${TEST_LAYER:-build/fork/test-layer}" automatic &
    layer=$!
    pids+=("$layer")
    expect_reply k layer
    kill "$layer"
    wait "$layer" || true
    unset 'pids[-1]'
    expect_reply k first
    finish
    echo "OK — mínimo XDG, tela cheia do cliente, escala e retorno do foco"
    exit
fi
if [[ ${1:-} == cold-bar ]]; then
    workspace '0'
    [[ ! -e $runtime/mare-$server.fifo ]]
    send A
    workspace '1 a1'
    bar '1 0 0 0'
    window "$red" first
    workspace '1 a1 first*'
    bar '1 0 1 1'
    send A
    workspace '0'
    bar '0 0 0 0'
    finish_bar
    finish
    echo "OK — a barra espera a primeira saída"
    exit
fi
if [[ ${1:-} == batch-hotplug ]]; then
    send 2
    window "$red" source
    workspace '2 a2 source*'
    send fb2
    window "$blue" other
    workspace '2 b2 other*'
    send 1aTU2
    window "$green" dest
    workspace '3 c2 dest*'
    send UU
    workspace '3 a2f source*'
    send X
    workspace '1 c2f dest source* other'
    expect_reply F "$red"
    # If every output goes away in one batch, park the active strip and focus.
    send TAC
    workspace '2 a2f dest source* other'
    send b
    window "$blue" parked
    workspace '2 b1 parked*'
    send aX
    workspace '0'
    send C
    workspace '1 b2f dest source* other'
    expect_reply F "$red"
    send 1
    workspace '1 b1 parked*'
    finish
    echo "OK — remoção simultânea escolhe a saída sobrevivente"
    exit
fi
if [[ ${1:-} == focus-hotplug ]]; then
    layer() {
        "${TEST_LAYER:-build/fork/test-layer}" "$1" &
        pids+=("$!")
        expect_reply k layer
    }

    close_layer() {
        kill "${pids[-1]}"
        wait "${pids[-1]}" || true
        unset 'pids[-1]'
        expect_reply k none
    }

    # Resize A in place with a window and a second output still attached.
    window "$red" first
    expect_reply k first
    strip '0 480*'
    mkfifo "$runtime/panel-in" "$runtime/panel-out"
    exec 9<>"$runtime/panel-in" 10<>"$runtime/panel-out"
    "${TEST_PANEL:-build/test-panel}" <&9 >&10 &
    panel=$!
    pids+=("$panel")
    read -r -t 2 panel_reply <&10
    [[ $panel_reply == ready ]]
    send Y
    strip '0 400*'
    expect "$red" 000000
    printf 'resize\n' >&9
    read -r -t 2 panel_reply <&10
    [[ $panel_reply == resized ]]

    # The layer on B has real keyboard focus while the layout selects A1.
    send b2a
    layer second
    send A
    expect_reply k layer
    printf 'remove\n' >&9
    read -r -t 2 panel_reply <&10
    [[ $panel_reply == removed ]]
    wait "$panel"
    close_layer

    # Park an automatic layer and restore both its surface and keyboard focus.
    layer automatic
    send C
    expect_reply k none
    send C
    expect_reply k layer
    close_layer

    # With the pointer over B, select the third output by keyboard.
    send ATbU
    window "$green" third
    expect_reply k third
    send C
    expect_reply k third
    finish
    echo "OK — foco de camadas e hotplug com três saídas"
    exit
fi
if [[ ${1:-} == hotplug ]]; then
    bar '1 1 0 0'

    window "$red" red
    workspace '2 a1 red*'
    bar '1 1 1 1'
    window "$blue" float
    workspace '2 a1 red float*'
    send t
    expect_reply v '480 90 480 360'
    send 2
    window "$green" full
    workspace '2 a2 full*'
    send f
    workspace '2 a2f full*'
    bar '2 1 1 1'
    send a1b
    window "$red" dest
    workspace '2 b1 dest*'

    # Remover a saída ativa durante o arrasto, com outro workspace oculto.
    send a
    workspace '2 a1 red float*'
    send dA
    workspace '1 b1 dest red float*'
    bar '1 0 0 0'
    expect_reply v '0 0 400 300'
    send bR
    expect_reply v '0 0 400 300'
    send 2
    workspace '1 b2f full*'
    expect_reply F "$green"
    send 1
    workspace '1 b1 dest red float*'

    # Remover a saída inativa preserva o foco e acrescenta suas colunas ao fim.
    send Aa
    workspace '2 a1'
    bar '1 1 0 0'
    window "$blue" extra
    workspace '2 a1 extra*'
    send bA
    workspace '1 b1 dest red float* extra'
    send 2
    workspace '1 b2f full*'

    # Alternar qual resolução retorna depois de perder a última saída.
    slot=b
    for _ in {1..10}; do
        if [[ $slot == b ]]; then
            send C
            workspace '0'
            bar '0 0 0 0'
            send A
            slot=a
        else
            send A
            workspace '0'
            bar '0 0 0 0'
            send C
            slot=b
        fi
        workspace "1 ${slot}2f full*"
        bar '2 0 1 1'
        expect_reply F "$green"
        send 1
        workspace "1 ${slot}1 dest red float* extra"
        send '['
        workspace "1 ${slot}1 dest* red float extra"
        send '>'
        workspace "1 ${slot}1 dest red* float extra"
        bar '1 0 2 3'
        send '>'
        workspace "1 ${slot}1 dest red float* extra"
        send '>'
        workspace "1 ${slot}1 dest red float extra*"
        send l2
        workspace "1 ${slot}2f full*"
    done
    # A saída restante mantém seu workspace quando a ativa exibia outro.
    send Aa
    workspace '2 a1'
    window "$blue" late
    workspace '2 a1 late*'
    bar '2 1 1 1'
    send A
    workspace '1 b2f full*'
    bar '2 0 1 1'
    send '1]'
    workspace '1 b1 dest red float extra late*'
    bar '1 0 4 4'

    # Fechar a janela focada sem saídas deve selecionar a vizinha no retorno.
    send C
    workspace '0'
    bar '0 0 0 0'
    kill "${pids[-1]}"
    wait "${pids[-1]}" || true
    unset 'pids[-1]'
    send C
    workspace '1 b1 dest red float extra*'
    bar '1 0 3 3'
    send '2'
    workspace '1 b2f full*'
    send C
    workspace '0'
    bar '0 0 0 0'
    finish_bar
    finish
    echo "OK — migração, foco e dez ciclos de saída"
    exit
fi
if [[ ${1:-} == clip ]]; then
    # The app ID doubles as the expected color under the pointer.
    columns() {
        local expected= color
        for color in "$@"; do
            expected+="${expected:+ }$color/${color/000000/-}"
        done
        expect_reply V "$expected"
        expect_reply S "$expected"
    }
    yellow=ffff00
    window "$red" "$red"
    expect_reply h "2 a1 $red*"
    send m
    columns "$red" "$red" "$red" 000000 000000 000000
    send b
    window "$blue" "$blue"
    expect_reply h "2 b1 $blue*"
    window "$green" "$green"
    expect_reply h "2 b1 $blue $green*"
    window "$yellow" "$yellow"
    expect_reply h "2 b1 $blue $green $yellow*"
    columns "$red" "$red" "$red" "$green" "$green" "$yellow"

    # Grow the last tile, then center the middle one with both neighbors cut.
    send u
    columns "$red" "$red" "$red" "$green" "$yellow" "$yellow"
    send lo
    columns "$red" "$red" "$red" "$blue" "$green" "$yellow"
    send j
    expect_reply h "2 b1 $blue $green* $yellow"
    columns "$red" "$red" "$red" "$blue" "$green" "$yellow"
    send u
    columns "$red" "$red" "$red" "$blue" "$green" "$green"
    send o
    columns "$red" "$red" "$red" "$blue" "$green" "$yellow"

    # Shrink the last tile by dragging its center to x=200 on the same output.
    send ']'
    columns "$red" "$red" "$red" "$green" "$yellow" "$yellow"
    send dbR
    columns "$red" "$red" "$red" "$blue" "$green" "$yellow"

    # A clipped tile on the left display must also stay on its own side.
    send am
    window "$green" "$green"
    expect_reply h "2 a1 $red $green*"
    window "$yellow" "$yellow"
    expect_reply h "2 a1 $red $green $yellow*"
    send '[o'
    columns 000000 "$red" "$green" "$blue" "$green" "$yellow"
    finish
    echo "OK — recorte e cliques ao redimensionar e centralizar em duas telas"
    exit
fi
if [[ ${1:-} == dual ]]; then
    # a e b levam o ponteiro ao monitor esquerdo e ao direito.
    send a
    window "$red"
    expect "$red" 000000
    send b
    window "$blue"
    expect "$red" "$blue"
    send 2
    expect "$red" 000000
    window "$green"
    expect "$red" "$green"
    send a2
    expect 000000 "$green"
    send b1
    expect 000000 "$blue"
    send a1
    expect "$red" "$blue"
    send D1
    expect 000000 "$blue"
    send 2b2
    expect "$red" "$green"
    finish
    echo "OK — áreas de trabalho independentes em dois monitores"
    exit
fi

window "$red"
expect "$red" 000000
send p
read -r -t 2 edge <&"${SWC[0]}"
[[ $edge == "005577 $red $red $red" ]]
window "$green"
expect "$red" "$green"
if [[ ${1:-} == resume ]]; then
    [[ ! -e $runtime/mare-$server.fifo ]]
    # Switch away during a drag. The real button release may go to another VT.
    send r
    strip '0 480 400*'
    send L
    read -r -t 2 held <&"${SWC[0]}"
    if [[ $held != '0 0' ]]; then
        echo "Expected zero buttons and modifiers after returning to the seat, got [$held]" >&2
        exit 1
    fi
    send arR
    strip '0 480 320*'
    send lj
    strip '0 504* 320'
    expect "$red" "$green"
    finish
    echo "OK — foco, arrasto e atalhos após retornar ao seat"
    exit
fi
if [[ ${1:-} == strip ]]; then
    # Viewport offset followed by column widths. * marks keyboard focus.
    for width in 480 504; do
        offset=$((width - 480))
        strip "$offset 480 $width*"
        window "$blue"
        expect "$green" "$blue"
        strip "$width 480 $width 480*"
        send '['
        expect "$red" "$green"
        strip "0 480* $width 480"
        send ']'
        expect "$green" "$blue"
        strip "$width 480 $width 480*"

        # Close blue mid-resize. Motion before button release must not resize green.
        send r
        strip "$((width - 80)) 480 $width 400*"
        send q
        expect "$red" "$green"
        strip "$offset 480 $width*"
        send aR
        strip "$offset 480 $width*"
        send j
        strip "$((offset + 24)) 480 $((width + 24))*"
    done

    # Send green, then the last window, without following either one.
    send s
    strip '0 480*'
    send s
    expect 000000 000000
    strip '0'
    send j2
    expect "$green" "$red"
    strip '48 528 480*'
    send j
    strip '72 528 504*'
    finish
    echo "OK — column widths, drag cancellation and workspace focus"
    exit
fi
if [[ ${1:-} == bench ]]; then
    for _ in {1..4}; do
        window "$red"
        expect "$green" "$red"
        window "$green"
        expect "$red" "$green"
    done
    grep '^VmRSS:' "/proc/$server/status"
    send B
    read -r -t 10 result <&"${SWC[0]}"
    echo "$result"
    finish
    exit
fi
state() {
    send "$1"
    expect_reply g "$2"
}
# An ordinary click on the left tile must direct keyboard actions to it.
send cm
expect "$red" "$red"
send 'm>'
expect "$red" "$green"
state m '1 0 0 480 0 0 0 0'
expect "$green" "$green"
state m '0 0 0 480 0 0 0 0'
expect "$red" "$green"
state t '0 0 1 480 480 90 480 360'
state z '0 0 1 480 400 60 480 360'
send Z
state x '0 0 1 480 400 60 400 330'
state ji '0 0 1 480 400 60 424 306'
state m '1 0 1 480 400 60 424 306'
expect "$green" "$green"
state ffm '0 0 1 480 400 60 424 306'
state 21 '0 0 1 480 400 60 424 306'
state t '0 0 0 480 400 60 424 306'
state x '0 0 0 400 400 60 424 306'
state j '0 0 0 424 400 60 424 306'
state t '0 0 1 424 400 60 424 306'
# The floating window stays above newly revealed tiles.
window "$blue"
expect "$red" "$blue" P
expect "$red" "$green"
window "$red"
expect "$blue" "$green"
send lll
expect "$red" "$green"
send '>>>'
expect "$blue" "$green"
# Return the float to the strip, then jump across both viewport edges.
send llt
expect "$green" "$blue"
send '['
expect "$red" "$green"
send ']'
expect "$blue" "$red"
finish
