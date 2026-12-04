-- =============================================================================
-- tb_mul.vhd -- Testbench ALU untuk Ekstensi M subset Zmmul
--
-- Menguji mul, mulh, mulhsu, mulhu dengan vektor positif, negatif, dan
-- kasus batas (0x80000000, 0xFFFFFFFF, 0x7FFFFFFF).
-- Jalankan: make sim-mul   (memakai XSim dari Vivado)
-- =============================================================================
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.rv_pkg.all;

entity tb_mul is
end entity tb_mul;

architecture sim of tb_mul is

  function hex8(v : std_logic_vector(31 downto 0)) return string is
    constant digits : string(1 to 16) := "0123456789ABCDEF";
    variable s   : string(1 to 8);
    variable nib : integer;
  begin
    for i in 0 to 7 loop
      nib := to_integer(unsigned(v((31 - i * 4) downto (28 - i * 4))));
      s(i + 1) := digits(nib + 1);
    end loop;
    return s;
  end function hex8;

  signal a, b, result : std_logic_vector(31 downto 0) := (others => '0');
  signal op           : alu_op_t := ALU_MUL;
  signal errors       : integer := 0;

begin

  dut : entity work.alu
    port map (a => a, b => b, op => op, result => result);

  process
    procedure check(constant name   : in string;
                    constant av     : in std_logic_vector(31 downto 0);
                    constant bv     : in std_logic_vector(31 downto 0);
                    constant ov     : in alu_op_t;
                    constant expect : in std_logic_vector(31 downto 0)) is
    begin
      a <= av; b <= bv; op <= ov;
      wait for 10 ns;
      if result /= expect then
        report name & " GAGAL: got 0x" & hex8(result) &
               " expect 0x" & hex8(expect) severity error;
        errors <= errors + 1;
      else
        report name & " OK" severity note;
      end if;
    end procedure check;
  begin
    check("MUL 0x12345678*0x0F0F0F0F", x"12345678", x"0F0F0F0F", ALU_MUL, x"3B2A1908");
    check("MUL -3*5",                  x"FFFFFFFD", x"00000005", ALU_MUL, x"FFFFFFF1");
    check("MUL -1*-1",                 x"FFFFFFFF", x"FFFFFFFF", ALU_MUL, x"00000001");
    check("MUL 0x80000000*0x80000000", x"80000000", x"80000000", ALU_MUL, x"00000000");
    check("MUL 0x7FFFFFFF*0x7FFFFFFF", x"7FFFFFFF", x"7FFFFFFF", ALU_MUL, x"00000001");

    check("MULH 0x12345678*0x0F0F0F0F", x"12345678", x"0F0F0F0F", ALU_MULH, x"01122334");
    check("MULH -3*5",                  x"FFFFFFFD", x"00000005", ALU_MULH, x"FFFFFFFF");
    check("MULH -1*-1",                 x"FFFFFFFF", x"FFFFFFFF", ALU_MULH, x"00000000");
    check("MULH 0x80000000*0x80000000", x"80000000", x"80000000", ALU_MULH, x"40000000");
    check("MULH 0x7FFFFFFF*0x7FFFFFFF", x"7FFFFFFF", x"7FFFFFFF", ALU_MULH, x"3FFFFFFF");
    check("MULH 0x7FFFFFFF*0x80000000", x"7FFFFFFF", x"80000000", ALU_MULH, x"C0000000");

    check("MULHSU 0x12345678*0x0F0F0F0F", x"12345678", x"0F0F0F0F", ALU_MULHSU, x"01122334");
    check("MULHSU -3*5",                  x"FFFFFFFD", x"00000005", ALU_MULHSU, x"FFFFFFFF");
    check("MULHSU -1*0xFFFFFFFF",         x"FFFFFFFF", x"FFFFFFFF", ALU_MULHSU, x"FFFFFFFF");
    check("MULHSU 0x80000000*0x80000000", x"80000000", x"80000000", ALU_MULHSU, x"C0000000");
    check("MULHSU 0x80000000*2",          x"80000000", x"00000002", ALU_MULHSU, x"FFFFFFFF");
    check("MULHSU 2*0xFFFFFFFF",          x"00000002", x"FFFFFFFF", ALU_MULHSU, x"00000001");
    check("MULHSU 0x7FFFFFFF*0x80000000", x"7FFFFFFF", x"80000000", ALU_MULHSU, x"3FFFFFFF");

    check("MULHU 0x12345678*0x9ABCDEF0", x"12345678", x"9ABCDEF0", ALU_MULHU, x"0B00EA4E");
    check("MULHU 0xFFFFFFFF*0xFFFFFFFF", x"FFFFFFFF", x"FFFFFFFF", ALU_MULHU, x"FFFFFFFE");
    check("MULHU 0x80000000*0x80000000", x"80000000", x"80000000", ALU_MULHU, x"40000000");
    check("MULHU 0x80000000*2",          x"80000000", x"00000002", ALU_MULHU, x"00000001");
    check("MULHU 0x7FFFFFFF*0x7FFFFFFF", x"7FFFFFFF", x"7FFFFFFF", ALU_MULHU, x"3FFFFFFF");
    check("MULHU 0x7FFFFFFF*0x80000000", x"7FFFFFFF", x"80000000", ALU_MULHU, x"3FFFFFFF");

    wait for 20 ns;
    assert errors = 0
      report "ADA " & integer'image(errors) & " TES GAGAL"
      severity failure;
    report "SEMUA TES MUL/MULH/MULHSU/MULHU LULUS" severity note;
    wait;
  end process;

end architecture sim;
