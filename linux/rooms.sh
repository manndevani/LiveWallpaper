#!/bin/sh
# rooms.sh - the light and the shader of every room a 3D model can stand in, for the assembler: room_light and room_text
# are lists of where each starts and ends (modelhelp.c). And the font of the Letters look.
echo '.section .rodata'
all='0 1 2 3 4 5 6 7 8 9 10 11'
list() { # name, before the number, after it
    for i in $all; do
        printf '%s%s: .incbin "%s%s%s"\n%s%s_end:\n' "$1" "$i" "$2" "$i" "$3" "$1" "$i"
    done
    printf '.section .data.rel.ro,"aw"\n.balign 8\n.global %s\n%s:\n' "$1" "$1"
    for i in $all; do printf '.8byte %s%s, %s%s_end\n' "$1" "$i" "$1" "$i"; done
    echo '.section .rodata'
}
list room_light ../src/rooms/ .jpg
list room_text ../shaders/stage/room .glsl
printf '.global letters_font, letters_font_end\nletters_font: .incbin "../src/scene/fonts/Monofur-PK7og.ttf"\nletters_font_end:\n'
echo '.section .note.GNU-stack,"",%progbits'
