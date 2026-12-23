package net.yehudae.esp32s3notificationsreceiver

import org.junit.Assert.assertEquals
import org.junit.Test

class QuietHoursTest {
    private fun quiet(start: Int, end: Int) =
        (0..23).filter { AppSettings.inQuietHours(it, start, end) }

    @Test
    fun overMidnight() = assertEquals((0..6) + (22..23), quiet(22, 7))

    @Test
    fun withinADay() = assertEquals((13..15).toList(), quiet(13, 16))

    @Test
    fun sameHourIsAllDay() = assertEquals((0..23).toList(), quiet(8, 8))
}
