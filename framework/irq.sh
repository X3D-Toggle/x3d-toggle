#!/bin/sh
## IPC bridge for the X3D Toggle IRQ binding workflow.

_l_dir_lib="$(cd "$(dirname "$0")" && pwd)"
. "$_l_dir_lib/framework.sh"

irq_generate() {
    /usr/bin/x3d-toggle irq-bind
}

if [ "$X3D_EXEC" = "1" ] && [ "$1" = "--gen-irq" ]; then
    irq_generate
fi

## end of IRQ.SH
