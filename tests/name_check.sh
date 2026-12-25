#!/bin/bash
# Sensu is its own design and names no other maker's product, company or model anywhere: not in a file, not in a commit
# message. This fails the build if one slips in. The names are put together from pieces here so that this file does not
# contain them itself. Whole words, any case, in every tracked text file and every commit message.
a='S'; b='SL'; c='Sol'; d='id St'; e='ate Lo'; f='gic'; g='Fus'; h='ion'; i='Ozo'; j='ne'; k='iZo'; l='tope'; m='Brain'; n='worx'
o='Transient Des'; p='igner'
words="\b(${a}${b}|${c}${d}${e}${f}|${g}${h}|${i}${j}|${k}${l}|${m}${n}|${o}${p})\b"
fail=0
if git grep -nIiE "$words"; then echo "name check failed (files)"; fail=1; fi
if git log --format=%B | grep -niE "$words"; then echo "name check failed (commit messages)"; fail=1; fi
[ $fail -eq 0 ] && echo "name check passed"
exit $fail
