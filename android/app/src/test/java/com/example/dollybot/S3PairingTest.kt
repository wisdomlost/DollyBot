package com.example.dollybot

import com.example.dollybot.connection.pairWithS3
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.IOException
import org.junit.Assert.*
import org.junit.Test

class S3PairingTest {
    private val key = "local-test-key-1234"

    @Test fun proofUsesExactlyTheNonceAndPreservesFirstFrame() {
        val nonce = ByteArray(32) { it.toByte() }
        val input = ByteArrayInputStream(nonce + byteArrayOf('K'.code.toByte(), 42))
        val out = ByteArrayOutputStream()
        pairWithS3(input, out, key)
        assertEquals(42, input.read())
        assertEquals("a40d599ab2db1aa4969c7f10426edb1379da8b08e4633a1d3e0a8c1e798a542b",
            out.toByteArray().joinToString("") { "%02x".format(it) })
    }

    @Test(expected = IOException::class)
    fun rejectsClosedPeer() {
        pairWithS3(ByteArrayInputStream(ByteArray(32)), ByteArrayOutputStream(), key)
    }

    @Test(expected = IllegalArgumentException::class)
    fun rejectsEmptyKey() {
        pairWithS3(ByteArrayInputStream(ByteArray(32)), ByteArrayOutputStream(), "")
    }
}
