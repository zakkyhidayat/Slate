package com.uscreen

import org.junit.Assert.assertEquals
import org.junit.Test

class DisplayOptionsTest {
    @Test
    fun sixteenByTenTabletGetsItsOwnSteps() {
        assertEquals(
            listOf(0 to 0, 1920 to 1200, 1280 to 800),
            displayOptionsFor(2560 to 1600),
        )
    }

    @Test
    fun phoneGetsStepsWithItsOwnAspect() {
        // The long side is the width whichever way the phone is held.
        assertEquals(
            listOf(0 to 0, 1800 to 810, 1200 to 540),
            displayOptionsFor(1080 to 2400),
        )
    }

    @Test
    fun unknownSizeFallsBackToTheSixteenByTenSteps() {
        assertEquals(
            listOf(0 to 0, 1920 to 1200, 1280 to 800),
            displayOptionsFor(0 to 0),
        )
    }
}
