using SimpleDigi.Macros;
using Xunit;

namespace SimpleDigi.Tests;

public class LiveTextTests
{
    [Theory]
    [InlineData("", "", "")]
    [InlineData("hel", "", "hel")]                      // a word being typed stays
    [InlineData("hello ", "hello ", "")]                // finished by a space: it goes
    [InlineData("hello wor", "hello ", "wor")]
    [InlineData("name is Chris\n", "name is Chris\n", "")]
    [InlineData("a  b", "a  ", "b")]
    public void FinishedWordsGoTheWordBeingTypedStays(string box, string send, string keep)
        => Assert.Equal((send, keep), LiveText.Split(box));
}
