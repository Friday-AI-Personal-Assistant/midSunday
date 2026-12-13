//! Shared streaming SHA-256 implementation for files and other readers.
use sha2::{Digest, Sha256};
use std::{fmt::Write as _, io::{self, Read}};

const HASH_BUFFER_BYTES: usize = 1024 * 1024;

/// Hashes the remaining bytes from an already-open reader without buffering the full input.
pub(crate) fn sha256_reader_hex(reader: &mut impl Read) -> io::Result<String> {
    let mut hasher = Sha256::new();
    let mut buffer = vec![0_u8; HASH_BUFFER_BYTES];
    loop {
        let count = reader.read(&mut buffer)?;
        if count == 0 { break; }
        hasher.update(&buffer[..count]);
    }

    let mut output = String::with_capacity(64);
    for byte in hasher.finalize() {
        let _ = write!(&mut output, "{byte:02x}");
    }
    Ok(output)
}

#[cfg(test)]
mod tests {
    use super::sha256_reader_hex;
    use sha2::Digest;
    use std::io::Cursor;

    #[test]
    fn hashes_empty_and_nonempty_readers_as_sha256_hex() {
        assert_eq!(sha256_reader_hex(&mut Cursor::new(Vec::<u8>::new())).unwrap(), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
        assert_eq!(sha256_reader_hex(&mut Cursor::new(b"abc".to_vec())).unwrap(), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    }

    #[test]
    fn hashes_large_inputs_across_multiple_buffer_reads() {
        let bytes = vec![0x5a; 2 * 1024 * 1024 + 37];
        let expected = sha2::Sha256::digest(&bytes);
        let expected = expected.iter().map(|byte| format!("{byte:02x}")).collect::<String>();
        assert_eq!(sha256_reader_hex(&mut Cursor::new(bytes)).unwrap(), expected);
    }
}
