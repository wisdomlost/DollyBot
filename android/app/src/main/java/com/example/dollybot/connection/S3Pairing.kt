package com.example.dollybot.connection

import java.io.DataInputStream
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import javax.crypto.Mac
import javax.crypto.spec.SecretKeySpec

/** One fresh nonce per connection. Use only on a private network. */
internal fun pairWithS3(input: InputStream, output: OutputStream, key: String) {
    require(key.matches(Regex("[A-Za-z0-9_-]{16,63}"))) { "配对密钥格式错误" }
    val nonce = ByteArray(32)
    DataInputStream(input).readFully(nonce)
    val mac = Mac.getInstance("HmacSHA256")
    mac.init(SecretKeySpec(key.toByteArray(Charsets.US_ASCII), "HmacSHA256"))
    output.write(mac.doFinal(nonce))
    output.flush()
    if (input.read() != 'K'.code) throw IOException("S3 拒绝连接，请检查 App 配对密钥")
}
