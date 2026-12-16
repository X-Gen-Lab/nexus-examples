# Source attribution

Historical application sources `apps/boot_blinky/main.c`,
`apps/rtos_pipeline/main.c` and `apps/industrial_model/main.c`, retained in the
[fixed source](https://github.com/X-Gen-Lab/nexus-examples/tree/98156b6b68a067628be725cf34d908463ac2b745), originate from the MIT-licensed Nexus repository,
commit `069dcf14f9cb1cd6fc4a869d87bf9827b91ce306`, respectively:

- `applications/blinky/main.c`
- `applications/freertos_demo/main.c`
- `examples/industrial_controller/main.c`

Copyright (c) 2026 Nexus Embedded Platform Team. The MIT notice is in `LICENSE`.
Current examples are maintained here independently. Platform and vendor
implementations are consumed through the pinned Nexus dependency; removing
historical examples from the active tree does not remove their attribution.

Third-party SDKs remain in that dependency and retain their original licenses
and source locks. This repository's MIT license does not replace those licenses.

Before the SDK migration, the
[example control kernels](https://github.com/X-Gen-Lab/nexus-examples/tree/1fbbdc0a3580a4866b2344cb09756ee703b75d93/recipes/control/motion)
were adapted from the MIT-licensed Nexus
[axis, current, drive, modulation and motor sources](https://github.com/X-Gen-Lab/nexus/tree/46fb3b143a58337b53f7710a2a547e7dab2187d9/components/control).
Copyright (c) 2026 Nexus Embedded Platform Team. See [LICENSE](LICENSE).
Current [control recipes](recipes/control/README.md) link the public targets
provided by the [pinned Nexus SDK](dependencies/nexus.lock.json).

The Native inference example uses [CMSIS-NN](https://github.com/ARM-software/CMSIS-NN)
from the pinned `external/cmsis-nn` submodule. Its original copyright notices
and [Apache License 2.0](https://github.com/X-Gen-Lab/CMSIS-NN/blob/22080c68d040c98139e6cb1549473e3149735f4d/LICENSE)
apply to the selected headers and kernels. The [source lock](dependencies/cmsis-nn.lock.json)
records the revision, tree and digests.
