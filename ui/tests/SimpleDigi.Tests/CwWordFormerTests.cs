using SimpleDigi.Cw;
using Xunit;

namespace SimpleDigi.Tests;

/// <summary>Word spaces a CW decoder missed are put back in the signal
/// browser's CW rows (CwWordFormer, from SimpleHPSDR).</summary>
public class CwWordFormerTests
{
    [Theory]
    [InlineData("K1XM CQSSK1XMK1XM ", "K1XM CQ SS K1XM K1XM ")]   // a call seen alone settles the run
    [InlineData("73AE0QDE ", "73 AE0Q DE ")]
    [InlineData("CQSS K1XM K1XM CQSS K9UIY ", "CQ SS K1XM K1XM CQ SS K9UIY ")]
    public void Run_together_words_are_split(string decoded, string formed) =>
        Assert.Equal(formed, CwWordFormer.Form(decoded));

    [Theory]
    [InlineData("CQ SS K1XM K1XM ")]          // nothing to do
    [InlineData("XQZJKWPL ")]                 // not made of known pieces: left alone
    [InlineData("TU 456 A K9UIY 59 IL <AS> ")]  // a prosign passes through
    public void Other_text_is_left_as_it_is(string decoded) =>
        Assert.Equal(decoded, CwWordFormer.Form(decoded));

    [Fact]
    public void The_word_still_being_received_is_not_touched() =>
        Assert.Equal("CQ SS K1XMK1XM", CwWordFormer.Form("CQSS K1XMK1XM"));

    [Fact]
    public void The_word_list_is_in_the_program() =>
        Assert.Equal("TNX FB QSO ", CwWordFormer.Form("TNXFBQSO "));
}
