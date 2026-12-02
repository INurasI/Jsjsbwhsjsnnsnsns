package com.tmnt2007.port

/**
 * Inventory-derived direct-ISO boot candidate. It is intentionally labeled as
 * a candidate: the scene resource may be incomplete and the GEO key is checked
 * by the bounded runtime parser when a user selects their own ISO.
 */
internal object Ps2LoadDefaults {
    const val FIRST_MAP_RESOURCE_CANDIDATE = 1245
    const val TURTLE_RESOURCE_CANDIDATE = 35
    const val TURTLE_GEO_KEY_CANDIDATE = 0x890008d1L
}
