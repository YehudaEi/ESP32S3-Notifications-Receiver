package net.yehudae.esp32s3notificationsreceiver

/** The calls that ring now. A second one can start before the first ends. */
class RingingCalls(
    private val silenceRinger: (Boolean) -> Unit,
    private val onChanged: (CallInfo?) -> Unit,
) {
    private val calls = LinkedHashMap<Int, CallInfo>()
    private var silenced: Int? = null

    operator fun contains(id: Int) = id in calls

    fun onRinging(call: CallInfo) {
        /* Only the call that the user silenced is silent, not the next one */
        if (call.id !in calls) unsilence()
        calls[call.id] = call
        onChanged(calls.values.last())
    }

    fun onEnded(id: Int) {
        if (calls.remove(id) == null) return
        if (id == silenced) unsilence()
        onChanged(calls.values.lastOrNull())
    }

    fun clear() = calls.keys.toList().forEach(::onEnded)

    fun silence(id: Int) {
        silenced = id
        silenceRinger(true)
    }

    private fun unsilence() {
        if (silenced == null) return
        silenced = null
        silenceRinger(false)
    }
}
