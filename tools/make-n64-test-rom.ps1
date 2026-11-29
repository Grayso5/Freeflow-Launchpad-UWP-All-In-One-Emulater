# Developer tool: writes a tiny Nintendo 64 homebrew ROM that sets up the video interface and fills the
# screen red. It exists to prove the N64 core, plugins and video path without a commercial game.
#   powershell -ExecutionPolicy Bypass -File tools\make-n64-test-rom.ps1 -Out C:\path\Red.z64
param([Parameter(Mandatory = $true)][string]$Out)

$code = New-Object System.Collections.Generic.List[uint32]
function I($v) { $script:code.Add([uint32](([int64]$v) -band 0xFFFFFFFFL)) }
function lui($rt, $imm) { I ((0x0F -shl 26) -bor ($rt -shl 16) -bor ($imm -band 0xFFFF)) }
function ori($rt, $rs, $imm) { I ((0x0D -shl 26) -bor ($rs -shl 21) -bor ($rt -shl 16) -bor ($imm -band 0xFFFF)) }
function sw($rt, $off, $rs) { I ((0x2B -shl 26) -bor ($rs -shl 21) -bor ($rt -shl 16) -bor ($off -band 0xFFFF)) }
function addiu($rt, $rs, $imm) { I ((0x09 -shl 26) -bor ($rs -shl 21) -bor ($rt -shl 16) -bor ($imm -band 0xFFFF)) }

$t0 = 8; $t1 = 9; $t2 = 10; $t3 = 11; $zero = 0
lui $t0 0xA440                                  # VI registers
function setreg($off, $hi, $lo) {
  if ($hi -ne 0) { lui $t1 $hi; ori $t1 $t1 $lo } else { ori $t1 $zero $lo }
  sw $t1 $off $t0
}
setreg 0x00 0 0x0203         # 32 bit colour, resample
setreg 0x04 0x0010 0         # framebuffer at 1 MB
setreg 0x08 0 320
setreg 0x0C 0 0x200
sw $zero 0x10 $t0
setreg 0x14 0x03E5 0x2239
setreg 0x18 0 0x020D
setreg 0x1C 0 0x0C15
setreg 0x20 0x0C15 0x0C15
setreg 0x24 0x006C 0x02EC
setreg 0x28 0x0025 0x01FF
setreg 0x2C 0x000E 0x0204
setreg 0x30 0 0x0200
setreg 0x34 0 0x0400
lui $t2 0xA010                                  # fill 320x240 words of red
lui $t3 0xA014; ori $t3 $t3 0xB000
lui $t1 0xFF00; ori $t1 $t1 0x00FF
$loop = $code.Count
sw $t1 0 $t2
addiu $t2 $t2 4
$bpos = $code.Count
I ((0x05 -shl 26) -bor ($t2 -shl 21) -bor ($t3 -shl 16) -bor (($loop - ($bpos + 1)) -band 0xFFFF)); I 0
I ((0x04 -shl 26) -bor ((-1) -band 0xFFFF)); I 0   # spin

$rom = New-Object byte[] 0x100000
$rom[0] = 0x80; $rom[1] = 0x37; $rom[2] = 0x12; $rom[3] = 0x40
$rom[7] = 0x0F; $rom[8] = 0x80; $rom[10] = 4; $rom[13] = 0x14; $rom[14] = 0x44
$name = [Text.Encoding]::ASCII.GetBytes('FREEFLOW RED TEST    '); [Array]::Copy($name, 0, $rom, 0x20, 20)
$rom[0x3B] = [byte][char]'N'; $rom[0x3C] = [byte][char]'F'; $rom[0x3D] = [byte][char]'F'; $rom[0x3E] = [byte][char]'E'
for ($i = 0; $i -lt $code.Count; $i++) {
  $v = $code[$i]; $o = 0x1000 + 4 * $i
  $rom[$o] = [byte](($v -shr 24) -band 0xFF); $rom[$o + 1] = [byte](($v -shr 16) -band 0xFF)
  $rom[$o + 2] = [byte](($v -shr 8) -band 0xFF); $rom[$o + 3] = [byte]($v -band 0xFF)
}

# A tiny boot stub at ROM 0x40 (where the real IPL3 boot code lives; it runs from DMEM at 0xA4000040):
# copy the first 4 KB of game code from the cartridge (0xB0001000) to RDRAM 0x80000400 and jump there.
$boot = New-Object System.Collections.Generic.List[uint32]
function B($v) { $script:boot.Add([uint32](([int64]$v) -band 0xFFFFFFFFL)) }
function bi($op, $rs, $rt, $imm) { B (($op -shl 26) -bor ($rs -shl 21) -bor ($rt -shl 16) -bor ($imm -band 0xFFFF)) }
bi 0x0F 0 8 0xB000;  bi 0x0D 8 8 0x1000        # t0 = 0xB0001000
bi 0x0F 0 9 0x8000;  bi 0x0D 9 9 0x0400        # t1 = 0x80000400
bi 0x0D 0 10 0x0400                            # t2 = 1024 words
$bl = $boot.Count
bi 0x23 8 11 0; bi 0x2B 9 11 0                 # lw t3,0(t0) ; sw t3,0(t1)
bi 0x09 8 8 4; bi 0x09 9 9 4; bi 0x09 10 10 (-1)
$bb = $boot.Count; bi 0x05 10 0 ($bl - ($bb + 1)); B 0   # bne t2,zero,loop ; nop
bi 0x0F 0 8 0x8000; bi 0x0D 8 8 0x0400
B ((8 -shl 21) -bor 0x08); B 0                 # jr t0 ; nop
for ($i = 0; $i -lt $boot.Count; $i++) {
  $v = $boot[$i]; $o = 0x40 + 4 * $i
  $rom[$o] = [byte](($v -shr 24) -band 0xFF); $rom[$o + 1] = [byte](($v -shr 16) -band 0xFF)
  $rom[$o + 2] = [byte](($v -shr 8) -band 0xFF); $rom[$o + 3] = [byte]($v -band 0xFF)
}
[IO.File]::WriteAllBytes($Out, $rom)
"wrote $Out ($($code.Count) instructions)"
