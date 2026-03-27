#!/bin/sh
BODY=$(awk '/^$/{found=1; next} found{print}' ./index.html)
LEN=$(echo "$BODY" | wc -c)
sed -i "s/Content-Length: PLACEHOLDER/Content-Length: $LEN/" ./index.html
