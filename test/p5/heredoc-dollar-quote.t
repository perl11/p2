# $" (and $') before a heredoc are variables, not string starts for the heredoc scan
{
    local $" = "|";
    my @a = (1, 2);
    print "@a\n";                      #=> 1|2
}
my $h = <<'END';
heredoc
END
chomp $h;
print "$h\n";                          #=> heredoc
