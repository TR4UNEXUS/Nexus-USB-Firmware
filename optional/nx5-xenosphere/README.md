# NX5 Xenosphere editions

These patches describe the two extra themed editions only. The regular NX5 sources and USB overlay remain the base. The packs use [Xenosphere 1.12.3](https://github.com/aks796/xenosphere/tree/afd9fcdd60784d3efc88f918c32bbffbed259614) and Vista 1.0-rc12 for emuMMC. The CardsNX edition also includes CardsNX 2.2 at revision `e7d4c9ccf0021a6178bafa0d534fc591de960cc6`.

Use a separate copy of the prepared NX5 core and the themed boot files. From its root run `patch -p1 --fuzz=0 < optional/nx5-xenosphere/nexus.patch`. This captures the corresponding changes in the kernel and both loader sources. The upstream patches are also included in the Xenosphere ZIPs under `licenses/Xenosphere/patches`. Apply the combined patch only once.

For the matching HOC build, use [Horizon OC 2.6.2](https://github.com/Horizon-OC/Horizon-OC/tree/8db271c). Apply `horizon-oc.patch` from its `Source/Atmosphere` directory before building its separate loader against the Xenosphere core. Keep that loader and the Xenosphere core together for the CFW emuMMC entry. The CFW sysMMC entry uses the standard NX5 versions.

These changes follow the upstream projects' licence terms. Preserve their licences and notices.
