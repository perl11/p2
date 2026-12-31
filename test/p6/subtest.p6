# The body of a subtest runs in every form. The expected output:
#=> 1..4
#=> # Subtest: description, block
#=>     1..2
#=>     ok 1 - a
#=>     ok 2 - b
#=> ok 1 - description, block
#=> # Subtest: description => block
#=>     ok 1 - c
#=>     1..1
#=> ok 2 - description => block
#=> # Subtest: block, description
#=>     1..1
#=>     ok 1 - d
#=> ok 3 - block, description
#=> # Subtest: nested
#=>     1..1
#=>     # Subtest: inner
#=>         1..1
#=>         ok 1 - e
#=>     ok 1 - inner
#=> ok 4 - nested
use Test;
plan 4;
subtest "description, block", { plan 2; ok 1, "a"; ok 1, "b"; };
subtest "description => block" => { ok 1, "c"; done-testing; };
subtest { plan 1; ok 1, "d"; }, "block, description";
subtest "nested", { plan 1; subtest "inner", { plan 1; ok 1, "e"; }; };
