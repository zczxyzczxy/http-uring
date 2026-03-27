# IO Uring HTTP Server

## Overview

To learn how fast io_uring can be, I am going to bottle-neck stress test this program while optimizing for minimal memory usage and minimal CPU usage.

We just serve a HTTP index file, we don't bother doing anything more, what more should web even do then serve a program anyway.

