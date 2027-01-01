# Date, DateTime, Instant, Duration, subclasses, role attributes in a mixin
{ my $d = Date.new("2024-02-29"); say $d, " ", $d.year, $d.month, $d.day, " ", $d.day-of-week, " ", $d.day-of-year, " ", $d.week.join("-"), " ", $d.is-leap-year, " ", $d.days-in-month; say $d + 1, " ", $d - 1, " ", $d - Date.new(2024,1,1), " ", $d.later(:1year), " ", $d.earlier(:2months); say $d.raku; say $d.daycount, " ", $d.truncated-to("month"), " ", $d.truncated-to("week"), " ", $d.succ, " ", $d.yyyy-mm-dd, " ", $d.mm-dd-yyyy, " ", $d.weekday-of-month, " ", $d.first-date-in-month, $d.last-date-in-month;
  my $t = DateTime.new(2024,2,29,13,5,7.5); say $t; say $t.hour, $t.minute, $t.second, " ", $t.whole-second, " ", $t.posix, " ", $t.Date, " ", $t.timezone, " ", $t.offset; say $t.later(:90minutes), " ", $t.truncated-to("hour"), " ", DateTime.new("2024-02-29T13:05:07+02:00").utc; say $t.in-timezone(3600), " ", $t.hh-mm-ss; say DateTime.new(0), " ", DateTime.new("2015-12-24T12:23:00Z") - DateTime.new("2015-12-23T12:23:00Z"); say $t.raku; say $t.Instant.^name; say $d < Date.new("2025-01-01"), $d cmp Date.new("2023-01-01"), $d ~~ Dateish;
  say (try Date.new("2023-02-29")) // $!.message; say $d.clone(:day(1)), " ", Date.new(:year(2020), :month(3)); say ($d..$d+3).elems; say Date.new("2024-01-31").later(:1month); say $d.DateTime; }
{ role A { has $.a = 42 }; role B { has $.b = 666 }; my $d = (Date.new("2020-01-01") but A) but B; say $d.a, $d.b, " ", $d; say DateTime.new("2020-01-01T00:00:00Z").Date ~~ Date:D; class E2 is Exception { has $.x; method message { "m $.x" } }; try die E2.new(x => 3); say $!.x, $!.message; my $fd = Date.new(2020,2,20, formatter => { "f" }); say $fd.first-date-in-month eqv Date.new(2020,2,1); say Duration.new(5) % 0.5, " ", Duration.new(-7) % 2; say Duration.new(7) % 2**66; }
{ my $dt1 = DateTime.new: :2017year, :11month, :15day, :18hour, :36minute, :second(17.25), :timezone(-5*3600);
  my $dt2 = DateTime.new: :2015year, :12month, :25day, :3hour, :6minute,  :second(7.77),  :timezone(14*3600);
  my $dur = Duration.new: 59826610.48; say $dt1 - $dt2; say $dur; say ($dt1-$dt2) eqv $dur; say $dt1 - $dur, " ", $dt2.in-timezone(-5*3600); say ($dt1-$dt2) == $dur; say $dt2.second, ($dt1-$dur).second; say ($dt1-$dur) eqv $dt2.in-timezone(-5*3600); }
say "hello world".substr(^5), "hello".substr(1..3); class FD is Date { has $.foo = 7; method two { $.foo * 2 } }; my $f = FD.new(2016, 2, 20, foo => 42); say $f, " ", $f.foo, " ", $f.two, " ", $f.year, " ", $f ~~ Date, " ", $f.succ; say FD.new("2020-01-01").foo; say FD.today.foo; class DT2 is DateTime { }; say DT2.new("2019-01-24T11:10:32").later(:1day);
#=> 2024-02-29 2024229 4 60 2024-9 True 29
#=> 2024-03-01 2024-02-28 59 2025-02-28 2023-12-29
#=> Date.new(2024,2,29)
#=> 60369 2024-02-01 2024-02-26 2024-03-01 2024-02-29 02-29-2024 5 2024-02-012024-02-29
#=> 2024-02-29T13:05:07.500000Z
#=> 1357.5 7 1709211907 2024-02-29 0 0
#=> 2024-02-29T14:35:07.500000Z 2024-02-29T13:00:00Z 2024-02-29T11:05:07Z
#=> 2024-02-29T14:05:07.500000+01:00 13:05:07
#=> 1970-01-01T00:00:00Z 86400
#=> DateTime.new(2024,2,29,13,5,7.5)
#=> Instant
#=> TrueMoreTrue
#=> Day out of range. Is: 29, should be in 1..28
#=> 2024-02-01 2020-03-01
#=> 4
#=> 2024-02-29
#=> 2024-02-29T00:00:00Z
#=> 42666 2020-01-01
#=> True
#=> 3m 3
#=> True
#=> 0 1
#=> 7
#=> 59826610.48
#=> 59826610.48
#=> True
#=> 2015-12-24T08:06:07.770000-05:00 2015-12-24T08:06:07.770000-05:00
#=> True
#=> 7.777.77
#=> True
#=> helloell
#=> 2016-02-20 42 84 2016 True 2016-02-21
#=> 7
#=> 7
#=> 2019-01-25T11:10:32Z
