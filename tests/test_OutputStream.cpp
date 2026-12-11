/*
  Copyright 2019 Equinor
  Copyright 2026 OPM-OP AS

  This file is part of the Open Porous Media project (OPM).

  OPM is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  OPM is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with OPM.  If not, see <http://www.gnu.org/licenses/>.
*/

#define BOOST_TEST_MODULE OutputStream

#include <boost/test/unit_test.hpp>

#include <opm/io/eclipse/OutputStream.hpp>

#include <opm/io/eclipse/EclFile.hpp>
#include <opm/io/eclipse/EclOutput.hpp>
#include <opm/io/eclipse/ERst.hpp>
#include <opm/io/eclipse/PaddedOutputString.hpp>
#include <opm/common/utility/TimeService.hpp>

#include <opm/io/eclipse/EclIOdata.hpp>

#include <algorithm>
#include <chrono>
#include <iterator>
#include <ostream>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include <opm/common/utility/FileSystem.hpp>

namespace Opm::EclIO {

    // Needed by BOOST_CHECK_EQUAL_COLLECTIONS.
    static std::ostream&
    operator<<(std::ostream& os, const EclFile::EclEntry& e)
    {
        os << "{ " << std::get<0>(e)
           << ", " << static_cast<int>(std::get<1>(e))
           << ", " << std::get<2>(e)
           << " }";

        return os;
    }

} // Namespace Opm::EclIO

namespace {
    template <class Coll>
    void check_is_close(const Coll& c1, const Coll& c2)
    {
        using ElmType = typename std::remove_cv<
            typename std::remove_reference<
                typename std::iterator_traits<
                    decltype(std::begin(c1))
                >::value_type
            >::type
        >::type;

        for (auto b1  = c1.begin(), e1 = c1.end(), b2 = c2.begin();
                  b1 != e1; ++b1, ++b2)
        {
            BOOST_CHECK_CLOSE(*b1, *b2, static_cast<ElmType>(1.0e-7));
        }
    }
} // Anonymous namespace

BOOST_AUTO_TEST_SUITE(FileName)

BOOST_AUTO_TEST_CASE(ResultSetDescriptor)
{
    const auto odir = std::string{"/x/y/z/"};
    const auto ext  = std::string{"F0123"};

    {
        const auto rset = ::Opm::EclIO::OutputStream::ResultSet {
            odir, "CASE"
        };

        const auto fname = outputFileName(rset, ext);

        BOOST_CHECK_EQUAL(fname, odir + "CASE.F0123");
    }

    {
        const auto rset = ::Opm::EclIO::OutputStream::ResultSet {
            odir, "CASE." // CASE DOT
        };

        const auto fname = outputFileName(rset, ext);

        BOOST_CHECK_EQUAL(fname, odir + "CASE.F0123");
    }

    {
        const auto rset = ::Opm::EclIO::OutputStream::ResultSet {
            odir, "CASE.01"
        };

        const auto fname = outputFileName(rset, ext);

        BOOST_CHECK_EQUAL(fname, odir + "CASE.01.F0123");
    }

    {
        const auto rset = ::Opm::EclIO::OutputStream::ResultSet {
            odir, "CASE.01." // CASE.01 DOT
        };

        const auto fname = outputFileName(rset, ext);

        BOOST_CHECK_EQUAL(fname, odir + "CASE.01.F0123");
    }
}

BOOST_AUTO_TEST_SUITE_END() // FileName

// ==========================================================================
class RSet
{
public:
    explicit RSet(std::string base)
        : odir_(std::filesystem::temp_directory_path() /
                Opm::unique_path("rset-%%%%"))
        , base_(std::move(base))
    {
        std::filesystem::create_directories(this->odir_);
    }

    ~RSet()
    {
        std::filesystem::remove_all(this->odir_);
    }

    operator ::Opm::EclIO::OutputStream::ResultSet() const
    {
        return { this->odir_.string(), this->base_ };
    }

private:
    std::filesystem::path odir_;
    std::string             base_;
};

// ==========================================================================

BOOST_AUTO_TEST_SUITE(Class_Init)

BOOST_AUTO_TEST_CASE(Unformatted)
{
    const auto rset = RSet("CASE");
    const auto fmt  = ::Opm::EclIO::OutputStream::Formatted{ false };

    {
        auto init = ::Opm::EclIO::OutputStream::Init {
            rset, fmt
        };

        init.write("I", std::vector<int>   {1, 7, 2, 9});
        init.write("L", std::vector<bool>  {true, false, false, true});
        init.write("S", std::vector<float> {3.1f, 4.1f, 59.265f});
        init.write("D", std::vector<double>{2.71, 8.21});
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "INIT");

        auto init = ::Opm::EclIO::EclFile{fname};

        BOOST_CHECK(init.hasKey("I"));
        BOOST_CHECK(init.hasKey("L"));
        BOOST_CHECK(init.hasKey("S"));
        BOOST_CHECK(init.hasKey("D"));

        {
            const auto vectors        = init.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"I", Opm::EclIO::eclArrType::INTE, 4},
                Opm::EclIO::EclFile::EclEntry{"L", Opm::EclIO::eclArrType::LOGI, 4},
                Opm::EclIO::EclFile::EclEntry{"S", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"D", Opm::EclIO::eclArrType::DOUB, 2},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        init.loadData();

        {
            const auto& I = init.get<int>("I");
            const auto  expect_I = std::vector<int>{ 1, 7, 2, 9 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& L = init.get<bool>("L");
            const auto  expect_L = std::vector<bool> {
                true, false, false, true,
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(L.begin(), L.end(),
                                          expect_L.begin(),
                                          expect_L.end());
        }

        {
            const auto& S = init.get<float>("S");
            const auto  expect_S = std::vector<float>{
                3.1f, 4.1f, 59.265f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& D = init.get<double>("D");
            const auto  expect_D = std::vector<double>{
                2.71, 8.21,
            };

            check_is_close(D, expect_D);
        }
    }

    // Second write request replaces original contents
    {
        auto init = ::Opm::EclIO::OutputStream::Init {
            rset, fmt
        };

        init.write("I2", std::vector<int>   {1, 2, 3, 4, 5, 6});
        init.write("L2", std::vector<bool>  {false, false, true, true});
        init.write("S2", std::vector<float> {-1.0f, 2.0f, -3.0e-4f});
        init.write("D2", std::vector<double>{2.71, 8.21, 18.28459});
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "INIT");

        auto init = ::Opm::EclIO::EclFile{fname};

        BOOST_CHECK(!init.hasKey("I"));
        BOOST_CHECK(!init.hasKey("L"));
        BOOST_CHECK(!init.hasKey("S"));
        BOOST_CHECK(!init.hasKey("D"));

        BOOST_CHECK(init.hasKey("I2"));
        BOOST_CHECK(init.hasKey("L2"));
        BOOST_CHECK(init.hasKey("S2"));
        BOOST_CHECK(init.hasKey("D2"));

        {
            const auto vectors        = init.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"I2", Opm::EclIO::eclArrType::INTE, 6},
                Opm::EclIO::EclFile::EclEntry{"L2", Opm::EclIO::eclArrType::LOGI, 4},
                Opm::EclIO::EclFile::EclEntry{"S2", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"D2", Opm::EclIO::eclArrType::DOUB, 3},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        init.loadData();

        {
            const auto& I = init.get<int>("I2");
            const auto  expect_I = std::vector<int>{ 1, 2, 3, 4, 5, 6 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& L = init.get<bool>("L2");
            const auto  expect_L = std::vector<bool> {
                false, false, true, true,
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(L.begin(), L.end(),
                                          expect_L.begin(),
                                          expect_L.end());
        }

        {
            const auto& S = init.get<float>("S2");
            const auto  expect_S = std::vector<float>{
                -1.0f, 2.0f, -3.0e-4f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& D = init.get<double>("D2");
            const auto  expect_D = std::vector<double>{
                2.71, 8.21, 18.28459,
            };

            check_is_close(D, expect_D);
        }
    }
}

BOOST_AUTO_TEST_CASE(Formatted)
{
    const auto rset = RSet("CASE");
    const auto fmt  = ::Opm::EclIO::OutputStream::Formatted{ true };

    {
        auto init = ::Opm::EclIO::OutputStream::Init {
            rset, fmt
        };

        init.write("I", std::vector<int>   {1, 7, 2, 9});
        init.write("L", std::vector<bool>  {true, false, false, true});
        init.write("S", std::vector<float> {3.1f, 4.1f, 59.265f});
        init.write("D", std::vector<double>{2.71, 8.21});
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "FINIT");

        auto init = ::Opm::EclIO::EclFile{fname};

        BOOST_CHECK(init.hasKey("I"));
        BOOST_CHECK(init.hasKey("L"));
        BOOST_CHECK(init.hasKey("S"));
        BOOST_CHECK(init.hasKey("D"));

        {
            const auto vectors        = init.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"I", Opm::EclIO::eclArrType::INTE, 4},
                Opm::EclIO::EclFile::EclEntry{"L", Opm::EclIO::eclArrType::LOGI, 4},
                Opm::EclIO::EclFile::EclEntry{"S", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"D", Opm::EclIO::eclArrType::DOUB, 2},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        init.loadData();

        {
            const auto& I = init.get<int>("I");
            const auto  expect_I = std::vector<int>{ 1, 7, 2, 9 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& L = init.get<bool>("L");
            const auto  expect_L = std::vector<bool> {
                true, false, false, true,
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(L.begin(), L.end(),
                                          expect_L.begin(),
                                          expect_L.end());
        }

        {
            const auto& S = init.get<float>("S");
            const auto  expect_S = std::vector<float>{
                3.1f, 4.1f, 59.265f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& D = init.get<double>("D");
            const auto  expect_D = std::vector<double>{
                2.71, 8.21,
            };

            check_is_close(D, expect_D);
        }
    }


    // Second write request replaces original contents
    {
        auto init = ::Opm::EclIO::OutputStream::Init {
            rset, fmt
        };

        init.write("I2", std::vector<int>   {1, 2, 3, 4, 5, 6});
        init.write("L2", std::vector<bool>  {false, false, true, true});
        init.write("S2", std::vector<float> {-1.0f, 2.0f, -3.0e-4f});
        init.write("D2", std::vector<double>{2.71, 8.21, 18.28459});
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "FINIT");

        auto init = ::Opm::EclIO::EclFile{fname};

        BOOST_CHECK(!init.hasKey("I"));
        BOOST_CHECK(!init.hasKey("L"));
        BOOST_CHECK(!init.hasKey("S"));
        BOOST_CHECK(!init.hasKey("D"));

        BOOST_CHECK(init.hasKey("I2"));
        BOOST_CHECK(init.hasKey("L2"));
        BOOST_CHECK(init.hasKey("S2"));
        BOOST_CHECK(init.hasKey("D2"));

        {
            const auto vectors        = init.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"I2", Opm::EclIO::eclArrType::INTE, 6},
                Opm::EclIO::EclFile::EclEntry{"L2", Opm::EclIO::eclArrType::LOGI, 4},
                Opm::EclIO::EclFile::EclEntry{"S2", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"D2", Opm::EclIO::eclArrType::DOUB, 3},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        init.loadData();

        {
            const auto& I = init.get<int>("I2");
            const auto  expect_I = std::vector<int>{ 1, 2, 3, 4, 5, 6 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& L = init.get<bool>("L2");
            const auto  expect_L = std::vector<bool> {
                false, false, true, true,
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(L.begin(), L.end(),
                                          expect_L.begin(),
                                          expect_L.end());
        }

        {
            const auto& S = init.get<float>("S2");
            const auto  expect_S = std::vector<float>{
                -1.0f, 2.0f, -3.0e-4f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& D = init.get<double>("D2");
            const auto  expect_D = std::vector<double>{
                2.71, 8.21, 18.28459,
            };

            check_is_close(D, expect_D);
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()

// ==========================================================================

BOOST_AUTO_TEST_SUITE(Class_Restart)

BOOST_AUTO_TEST_CASE(Unformatted_Unified)
{
    const auto rset = RSet("CASE");
    const auto fmt  = ::Opm::EclIO::OutputStream::Formatted{ false };
    const auto unif = ::Opm::EclIO::OutputStream::Unified  { true };

    {
        const auto seqnum = 1;
        auto rst = ::Opm::EclIO::OutputStream::Restart {
            rset, seqnum, fmt, unif
        };

        rst.write("I", std::vector<int>        {1, 7, 2, 9});
        rst.write("L", std::vector<bool>       {true, false, false, true});
        rst.write("S", std::vector<float>      {3.1f, 4.1f, 59.265f});
        rst.write("D", std::vector<double>     {2.71, 8.21});
        rst.write("Z", std::vector<std::string>{"W1", "W2"});
    }

    {
        const auto seqnum = 13;
        auto rst = ::Opm::EclIO::OutputStream::Restart {
            rset, seqnum, fmt, unif
        };

        rst.write("I", std::vector<int>        {35, 51, 13});
        rst.write("L", std::vector<bool>       {true, true, true, false});
        rst.write("S", std::vector<float>      {17.29e-02f, 1.4142f});
        rst.write("D", std::vector<double>     {0.6931, 1.6180, 123.45e6});
        rst.write("Z", std::vector<std::string>{"G1", "FIELD"});
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "UNRST");

        auto rst = ::Opm::EclIO::ERst{fname};

        BOOST_CHECK(rst.hasReportStepNumber( 1));
        BOOST_CHECK(rst.hasReportStepNumber(13));

        {
            const auto seqnum        = rst.listOfReportStepNumbers();
            const auto expect_seqnum = std::vector<int>{1, 13};

            BOOST_CHECK_EQUAL_COLLECTIONS(seqnum.begin(), seqnum.end(),
                                          expect_seqnum.begin(),
                                          expect_seqnum.end());
        }

        {
            const auto vectors        = rst.listOfRstArrays(13);
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"SEQNUM", Opm::EclIO::eclArrType::INTE, 1},
                Opm::EclIO::EclFile::EclEntry{"I", Opm::EclIO::eclArrType::INTE, 3},
                Opm::EclIO::EclFile::EclEntry{"L", Opm::EclIO::eclArrType::LOGI, 4},
                Opm::EclIO::EclFile::EclEntry{"S", Opm::EclIO::eclArrType::REAL, 2},
                Opm::EclIO::EclFile::EclEntry{"D", Opm::EclIO::eclArrType::DOUB, 3},
                Opm::EclIO::EclFile::EclEntry{"Z", Opm::EclIO::eclArrType::CHAR, 2},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        rst.loadReportStepNumber(13);

        {
            const auto& I = rst.getRestartData<int>("I", 13, 0);
            const auto  expect_I = std::vector<int>{ 35, 51, 13};
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& L = rst.getRestartData<bool>("L", 13, 0);
            const auto  expect_L = std::vector<bool> {
                true, true, true, false,
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(L.begin(), L.end(),
                                          expect_L.begin(),
                                          expect_L.end());
        }

        {
            const auto& S = rst.getRestartData<float>("S", 13, 0);
            const auto  expect_S = std::vector<float>{
                17.29e-02f, 1.4142f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& D = rst.getRestartData<double>("D", 13, 0);
            const auto  expect_D = std::vector<double>{
                0.6931, 1.6180, 123.45e6,
            };

            check_is_close(D, expect_D);
        }

        {
            const auto& Z = rst.getRestartData<std::string>("Z", 13, 0);
            const auto  expect_Z = std::vector<std::string>{
                "G1", "FIELD",  // ERst trims trailing blanks
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(),
                                          expect_Z.end());
        }
    }

    {
        const auto seqnum = 5;  // Before 13.  Should overwrite 13
        auto rst = ::Opm::EclIO::OutputStream::Restart {
            rset, seqnum, fmt, unif
        };

        rst.write("I", std::vector<int>        {1, 2, 3, 4});
        rst.write("L", std::vector<bool>       {false, false, false, true});
        rst.write("S", std::vector<float>      {1.23e-04f, 1.234e5f, -5.4321e-9f});
        rst.write("D", std::vector<double>     {0.6931, 1.6180});
        rst.write("Z", std::vector<std::string>{"HELLO", ", ", "WORLD"});
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "UNRST");

        auto rst = ::Opm::EclIO::ERst{fname};

        BOOST_CHECK( rst.hasReportStepNumber( 1));
        BOOST_CHECK( rst.hasReportStepNumber( 5));
        BOOST_CHECK(!rst.hasReportStepNumber(13));

        {
            const auto seqnum        = rst.listOfReportStepNumbers();
            const auto expect_seqnum = std::vector<int>{1, 5};

            BOOST_CHECK_EQUAL_COLLECTIONS(seqnum.begin(), seqnum.end(),
                                          expect_seqnum.begin(),
                                          expect_seqnum.end());
        }

        {
            const auto vectors        = rst.listOfRstArrays(5);
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"SEQNUM", Opm::EclIO::eclArrType::INTE, 1},
                Opm::EclIO::EclFile::EclEntry{"I", Opm::EclIO::eclArrType::INTE, 4},
                Opm::EclIO::EclFile::EclEntry{"L", Opm::EclIO::eclArrType::LOGI, 4},
                Opm::EclIO::EclFile::EclEntry{"S", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"D", Opm::EclIO::eclArrType::DOUB, 2},
                Opm::EclIO::EclFile::EclEntry{"Z", Opm::EclIO::eclArrType::CHAR, 3},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        rst.loadReportStepNumber(5);

        {
            const auto& I = rst.getRestartData<int>("I", 5, 0);
            const auto  expect_I = std::vector<int>{ 1, 2, 3, 4 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& L = rst.getRestartData<bool>("L", 5, 0);
            const auto  expect_L = std::vector<bool> {
                false, false, false, true,
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(L.begin(), L.end(),
                                          expect_L.begin(),
                                          expect_L.end());
        }

        {
            const auto& S = rst.getRestartData<float>("S", 5, 0);
            const auto  expect_S = std::vector<float>{
                1.23e-04f, 1.234e5f, -5.4321e-9f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& D = rst.getRestartData<double>("D", 5, 0);
            const auto  expect_D = std::vector<double>{
                0.6931, 1.6180,
            };

            check_is_close(D, expect_D);
        }

        {
            const auto& Z = rst.getRestartData<std::string>("Z", 5, 0);
            const auto  expect_Z = std::vector<std::string>{
                "HELLO", ",", "WORLD",  // ERst trims trailing blanks
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(),
                                          expect_Z.end());
        }
    }

    {
        const auto seqnum = 13;
        auto rst = ::Opm::EclIO::OutputStream::Restart {
            rset, seqnum, fmt, unif
        };

        rst.write("I", std::vector<int>        {35, 51, 13});
        rst.write("L", std::vector<bool>       {true, true, true, false});
        rst.write("S", std::vector<float>      {17.29e-02f, 1.4142f});
        rst.write("D", std::vector<double>     {0.6931, 1.6180, 123.45e6});
        rst.write("Z", std::vector<std::string>{"G1", "FIELD"});
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "UNRST");

        auto rst = ::Opm::EclIO::ERst{fname};

        BOOST_CHECK(rst.hasReportStepNumber( 1));
        BOOST_CHECK(rst.hasReportStepNumber( 5));
        BOOST_CHECK(rst.hasReportStepNumber(13));

        {
            const auto seqnum        = rst.listOfReportStepNumbers();
            const auto expect_seqnum = std::vector<int>{1, 5, 13};

            BOOST_CHECK_EQUAL_COLLECTIONS(seqnum.begin(), seqnum.end(),
                                          expect_seqnum.begin(),
                                          expect_seqnum.end());
        }

        {
            const auto vectors        = rst.listOfRstArrays(13);
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"SEQNUM", Opm::EclIO::eclArrType::INTE, 1},
                Opm::EclIO::EclFile::EclEntry{"I", Opm::EclIO::eclArrType::INTE, 3},
                Opm::EclIO::EclFile::EclEntry{"L", Opm::EclIO::eclArrType::LOGI, 4},
                Opm::EclIO::EclFile::EclEntry{"S", Opm::EclIO::eclArrType::REAL, 2},
                Opm::EclIO::EclFile::EclEntry{"D", Opm::EclIO::eclArrType::DOUB, 3},
                Opm::EclIO::EclFile::EclEntry{"Z", Opm::EclIO::eclArrType::CHAR, 2},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        rst.loadReportStepNumber(13);

        {
            const auto& I = rst.getRestartData<int>("I", 13, 0);
            const auto  expect_I = std::vector<int>{ 35, 51, 13};
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& L = rst.getRestartData<bool>("L", 13, 0);
            const auto  expect_L = std::vector<bool> {
                true, true, true, false,
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(L.begin(), L.end(),
                                          expect_L.begin(),
                                          expect_L.end());
        }

        {
            const auto& S = rst.getRestartData<float>("S", 13, 0);
            const auto  expect_S = std::vector<float>{
                17.29e-02f, 1.4142f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& D = rst.getRestartData<double>("D", 13, 0);
            const auto  expect_D = std::vector<double>{
                0.6931, 1.6180, 123.45e6,
            };

            check_is_close(D, expect_D);
        }

        {
            const auto& Z = rst.getRestartData<std::string>("Z", 13, 0);
            const auto  expect_Z = std::vector<std::string>{
                "G1", "FIELD",  // ERst trims trailing blanks
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(),
                                          expect_Z.end());
        }
    }
}

BOOST_AUTO_TEST_CASE(Formatted_Separate)
{
    const auto rset = RSet("CASE.T01.");
    const auto fmt  = ::Opm::EclIO::OutputStream::Formatted{ true };
    const auto unif = ::Opm::EclIO::OutputStream::Unified  { false };

    {
        const auto seqnum = 1;
        auto rst = ::Opm::EclIO::OutputStream::Restart {
            rset, seqnum, fmt, unif
        };

        rst.write("I", std::vector<int>        {1, 7, 2, 9});
        rst.write("L", std::vector<bool>       {true, false, false, true});
        rst.write("S", std::vector<float>      {3.1f, 4.1f, 59.265f});
        rst.write("D", std::vector<double>     {2.71, 8.21});
        rst.write("Z", std::vector<std::string>{"W1", "W2"});
    }

    {
        const auto seqnum = 13;
        auto rst = ::Opm::EclIO::OutputStream::Restart {
            rset, seqnum, fmt, unif
        };

        rst.write("I", std::vector<int>        {35, 51, 13});
        rst.write("L", std::vector<bool>       {true, true, true, false});
        rst.write("S", std::vector<float>      {17.29e-02f, 1.4142f});
        rst.write("D", std::vector<double>     {0.6931, 1.6180, 123.45e6});
        rst.write("Z", std::vector<std::string>{"G1", "FIELD"});
    }

    {
        using ::Opm::EclIO::OutputStream::Restart;

        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "F0013");

        auto rst = ::Opm::EclIO::EclFile{fname};

        {
            const auto vectors        = rst.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                // No SEQNUM in separate output files
                Opm::EclIO::EclFile::EclEntry{"I", Opm::EclIO::eclArrType::INTE, 3},
                Opm::EclIO::EclFile::EclEntry{"L", Opm::EclIO::eclArrType::LOGI, 4},
                Opm::EclIO::EclFile::EclEntry{"S", Opm::EclIO::eclArrType::REAL, 2},
                Opm::EclIO::EclFile::EclEntry{"D", Opm::EclIO::eclArrType::DOUB, 3},
                Opm::EclIO::EclFile::EclEntry{"Z", Opm::EclIO::eclArrType::CHAR, 2},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        rst.loadData();

        {
            const auto& I = rst.get<int>("I");
            const auto  expect_I = std::vector<int>{ 35, 51, 13 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& L = rst.get<bool>("L");
            const auto  expect_L = std::vector<bool> {
                true, true, true, false,
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(L.begin(), L.end(),
                                          expect_L.begin(),
                                          expect_L.end());
        }

        {
            const auto& S = rst.get<float>("S");
            const auto  expect_S = std::vector<float>{
                17.29e-02f, 1.4142f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& D = rst.get<double>("D");
            const auto  expect_D = std::vector<double>{
                0.6931, 1.6180, 123.45e6,
            };

            check_is_close(D, expect_D);
        }

        {
            const auto& Z = rst.get<std::string>("Z");
            const auto  expect_Z = std::vector<std::string>{
                "G1", "FIELD",  // ERst trims trailing blanks
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(),
                                          expect_Z.end());
        }
    }

    {
        // Separate output.  Step 13 should be unaffected.
        const auto seqnum = 5;
        auto rst = ::Opm::EclIO::OutputStream::Restart {
            rset, seqnum, fmt, unif
        };

        rst.write("I", std::vector<int>        {1, 2, 3, 4});
        rst.write("L", std::vector<bool>       {false, false, false, true});
        rst.write("S", std::vector<float>      {1.23e-04f, 1.234e5f, -5.4321e-9f});
        rst.write("D", std::vector<double>     {0.6931, 1.6180});
        rst.write("Z", std::vector<std::string>{"HELLO", ", ", "WORLD"});
    }

    {
        using ::Opm::EclIO::OutputStream::Restart;

        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "F0005");

        auto rst = ::Opm::EclIO::EclFile{fname};

        {
            const auto vectors        = rst.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                // No SEQNUM in separate output files
                Opm::EclIO::EclFile::EclEntry{"I", Opm::EclIO::eclArrType::INTE, 4},
                Opm::EclIO::EclFile::EclEntry{"L", Opm::EclIO::eclArrType::LOGI, 4},
                Opm::EclIO::EclFile::EclEntry{"S", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"D", Opm::EclIO::eclArrType::DOUB, 2},
                Opm::EclIO::EclFile::EclEntry{"Z", Opm::EclIO::eclArrType::CHAR, 3},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        rst.loadData();

        {
            const auto& I = rst.get<int>("I");
            const auto  expect_I = std::vector<int>{ 1, 2, 3, 4 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& L = rst.get<bool>("L");
            const auto  expect_L = std::vector<bool> {
                false, false, false, true,
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(L.begin(), L.end(),
                                          expect_L.begin(),
                                          expect_L.end());
        }

        {
            const auto& S = rst.get<float>("S");
            const auto  expect_S = std::vector<float>{
                1.23e-04f, 1.234e5f, -5.4321e-9f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& D = rst.get<double>("D");
            const auto  expect_D = std::vector<double>{
                0.6931, 1.6180,
            };

            check_is_close(D, expect_D);
        }

        {
            const auto& Z = rst.get<std::string>("Z");
            const auto  expect_Z = std::vector<std::string>{
                "HELLO", ",", "WORLD",  // ERst trims trailing blanks
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(),
                                          expect_Z.end());
        }
    }

    // -------------------------------------------------------
    // Don't rewrite step 13.  Output file should still exist.
    // -------------------------------------------------------

    {
        using ::Opm::EclIO::OutputStream::Restart;

        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "F0013");

        auto rst = ::Opm::EclIO::EclFile{fname};

        {
            const auto vectors        = rst.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                // No SEQNUM in separate output files.
                Opm::EclIO::EclFile::EclEntry{"I", Opm::EclIO::eclArrType::INTE, 3},
                Opm::EclIO::EclFile::EclEntry{"L", Opm::EclIO::eclArrType::LOGI, 4},
                Opm::EclIO::EclFile::EclEntry{"S", Opm::EclIO::eclArrType::REAL, 2},
                Opm::EclIO::EclFile::EclEntry{"D", Opm::EclIO::eclArrType::DOUB, 3},
                Opm::EclIO::EclFile::EclEntry{"Z", Opm::EclIO::eclArrType::CHAR, 2},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        rst.loadData();

        {
            const auto& I = rst.get<int>("I");
            const auto  expect_I = std::vector<int>{ 35, 51, 13 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& L = rst.get<bool>("L");
            const auto  expect_L = std::vector<bool> {
                true, true, true, false,
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(L.begin(), L.end(),
                                          expect_L.begin(),
                                          expect_L.end());
        }

        {
            const auto& S = rst.get<float>("S");
            const auto  expect_S = std::vector<float>{
                17.29e-02f, 1.4142f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& D = rst.get<double>("D");
            const auto  expect_D = std::vector<double>{
                0.6931, 1.6180, 123.45e6,
            };

            check_is_close(D, expect_D);
        }

        {
            const auto& Z = rst.get<std::string>("Z");
            const auto  expect_Z = std::vector<std::string>{
                "G1", "FIELD",  // ERst trims trailing blanks
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(),
                                          expect_Z.end());
        }
    }
}

BOOST_AUTO_TEST_SUITE_END() // Class_Restart

// ==========================================================================

BOOST_AUTO_TEST_SUITE(Class_RFT)

BOOST_AUTO_TEST_CASE(Unformatted_New)
{
    using Char8 = ::Opm::EclIO::PaddedOutputString<8>;

    const auto rset  = RSet("CASE");
    const auto fmt   = ::Opm::EclIO::OutputStream::Formatted{ false };
    const auto exist = ::Opm::EclIO::OutputStream::RFT::OpenExisting{ false };

    {
        auto rft = ::Opm::EclIO::OutputStream::RFT {
            rset, fmt, exist
        };

        rft.write("I", std::vector<int>   {1, 7, 2, 9});
        rft.write("S", std::vector<float> {3.1f, 4.1f, 59.265f});
        rft.write("Z", std::vector<Char8> {
            Char8{"  Hello "}, Char8{" World "}
        });
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "RFT");

        auto rft = ::Opm::EclIO::EclFile{fname};

        BOOST_CHECK(rft.hasKey("I"));
        BOOST_CHECK(rft.hasKey("S"));
        BOOST_CHECK(rft.hasKey("Z"));
        BOOST_CHECK(!rft.hasKey("C"));

        {
            const auto vectors        = rft.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"I", Opm::EclIO::eclArrType::INTE, 4},
                Opm::EclIO::EclFile::EclEntry{"S", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"Z", Opm::EclIO::eclArrType::CHAR, 2},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        rft.loadData();

        {
            const auto& I = rft.get<int>("I");
            const auto  expect_I = std::vector<int>{ 1, 7, 2, 9 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& S = rft.get<float>("S");
            const auto  expect_S = std::vector<float>{
                3.1f, 4.1f, 59.265f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& Z = rft.get<std::string>("Z");
            const auto  expect_Z = std::vector<std::string>{
                "  Hello", " World" // Trailing blanks trimmed
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(), expect_Z.end());
        }
    }

    {
        auto rft = ::Opm::EclIO::OutputStream::RFT {
            rset, fmt, exist
        };

        rft.write("I2", std::vector<int>   {11, 22, 33});
        rft.write("S2", std::vector<float> {2.71f, 828.1f, 8.218f});
        rft.write("Z2", std::vector<Char8> {
            Char8{"Good B"}, Char8{" ye"}, Char8{ "W0rlD" },
        });
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "RFT");

        auto rft = ::Opm::EclIO::EclFile{fname};

        BOOST_CHECK(!rft.hasKey("I"));
        BOOST_CHECK(!rft.hasKey("S"));
        BOOST_CHECK(!rft.hasKey("Z"));

        BOOST_CHECK(rft.hasKey("I2"));
        BOOST_CHECK(rft.hasKey("S2"));
        BOOST_CHECK(rft.hasKey("Z2"));

        {
            const auto vectors        = rft.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"I2", Opm::EclIO::eclArrType::INTE, 3},
                Opm::EclIO::EclFile::EclEntry{"S2", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"Z2", Opm::EclIO::eclArrType::CHAR, 3},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        rft.loadData();

        {
            const auto& I = rft.get<int>("I2");
            const auto  expect_I = std::vector<int>{ 11, 22, 33 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& S = rft.get<float>("S2");
            const auto  expect_S = std::vector<float>{
                2.71f, 828.1f, 8.218f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& Z = rft.get<std::string>("Z2");
            const auto  expect_Z = std::vector<std::string>{
                "Good B", " ye", "W0rlD"
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(), expect_Z.end());
        }
    }
}

BOOST_AUTO_TEST_CASE(Unformatted_Existing)
{
    using Char8 = ::Opm::EclIO::PaddedOutputString<8>;

    const auto rset  = RSet("CASE");
    const auto fmt   = ::Opm::EclIO::OutputStream::Formatted{ false };
    const auto exist = ::Opm::EclIO::OutputStream::RFT::OpenExisting{ true };

    {
        auto rft = ::Opm::EclIO::OutputStream::RFT {
            rset, fmt, exist
        };

        rft.write("I", std::vector<int>   {1, 7, 2, 9});
        rft.write("S", std::vector<float> {3.1f, 4.1f, 59.265f});
        rft.write("Z", std::vector<Char8> {
            Char8{"  Hello "}, Char8{" World "}
        });
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "RFT");

        auto rft = ::Opm::EclIO::EclFile{fname};

        BOOST_CHECK(rft.hasKey("I"));
        BOOST_CHECK(rft.hasKey("S"));
        BOOST_CHECK(rft.hasKey("Z"));

        BOOST_CHECK(!rft.hasKey("C"));

        {
            const auto vectors        = rft.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"I", Opm::EclIO::eclArrType::INTE, 4},
                Opm::EclIO::EclFile::EclEntry{"S", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"Z", Opm::EclIO::eclArrType::CHAR, 2},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        rft.loadData();

        {
            const auto& I = rft.get<int>("I");
            const auto  expect_I = std::vector<int>{ 1, 7, 2, 9 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& S = rft.get<float>("S");
            const auto  expect_S = std::vector<float>{
                3.1f, 4.1f, 59.265f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& Z = rft.get<std::string>("Z");
            const auto  expect_Z = std::vector<std::string>{
                "  Hello", " World" // Trailing blanks trimmed
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(), expect_Z.end());
        }
    }

    {
        auto rft = ::Opm::EclIO::OutputStream::RFT {
            rset, fmt, exist
        };

        rft.write("I2", std::vector<int>   {11, 22, 33});
        rft.write("S2", std::vector<float> {2.71f, 828.1f, 8.218f});
        rft.write("Z2", std::vector<Char8> {
            Char8{"Good B"}, Char8{" ye"}, Char8{ "W0rlD" },
        });
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "RFT");

        auto rft = ::Opm::EclIO::EclFile{fname};

        BOOST_CHECK(rft.hasKey("I"));
        BOOST_CHECK(rft.hasKey("S"));
        BOOST_CHECK(rft.hasKey("Z"));
        BOOST_CHECK(rft.hasKey("I2"));
        BOOST_CHECK(rft.hasKey("S2"));
        BOOST_CHECK(rft.hasKey("Z2"));

        BOOST_CHECK(!rft.hasKey("C"));

        {
            const auto vectors        = rft.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"I", Opm::EclIO::eclArrType::INTE, 4},
                Opm::EclIO::EclFile::EclEntry{"S", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"Z", Opm::EclIO::eclArrType::CHAR, 2},
                Opm::EclIO::EclFile::EclEntry{"I2", Opm::EclIO::eclArrType::INTE, 3},
                Opm::EclIO::EclFile::EclEntry{"S2", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"Z2", Opm::EclIO::eclArrType::CHAR, 3},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        rft.loadData();

        {
            const auto& I = rft.get<int>("I");
            const auto  expect_I = std::vector<int>{ 1, 7, 2, 9 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& S = rft.get<float>("S");
            const auto  expect_S = std::vector<float>{
                3.1f, 4.1f, 59.265f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& Z = rft.get<std::string>("Z");
            const auto  expect_Z = std::vector<std::string>{
                "  Hello", " World" // Trailing blanks trimmed
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(), expect_Z.end());
        }
        {
            const auto& I = rft.get<int>("I2");
            const auto  expect_I = std::vector<int>{ 11, 22, 33 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& S = rft.get<float>("S2");
            const auto  expect_S = std::vector<float>{
                2.71f, 828.1f, 8.218f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& Z = rft.get<std::string>("Z2");
            const auto  expect_Z = std::vector<std::string>{
                "Good B", " ye", "W0rlD"
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(), expect_Z.end());
        }
    }
}

BOOST_AUTO_TEST_CASE(Formatted_New)
{
    using Char8 = ::Opm::EclIO::PaddedOutputString<8>;

    const auto rset  = RSet("CASE");
    const auto fmt   = ::Opm::EclIO::OutputStream::Formatted{ true };
    const auto exist = ::Opm::EclIO::OutputStream::RFT::OpenExisting{ false };

    {
        auto rft = ::Opm::EclIO::OutputStream::RFT {
            rset, fmt, exist
        };

        rft.write("I", std::vector<int>   {1, 7, 2, 9});
        rft.write("S", std::vector<float> {3.1f, 4.1f, 59.265f});
        rft.write("Z", std::vector<Char8> {
            Char8{"  Hello "}, Char8{" World "}
        });
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "FRFT");

        auto rft = ::Opm::EclIO::EclFile{fname};

        BOOST_CHECK(rft.hasKey("I"));
        BOOST_CHECK(rft.hasKey("S"));
        BOOST_CHECK(rft.hasKey("Z"));
        BOOST_CHECK(!rft.hasKey("C"));

        {
            const auto vectors        = rft.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"I", Opm::EclIO::eclArrType::INTE, 4},
                Opm::EclIO::EclFile::EclEntry{"S", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"Z", Opm::EclIO::eclArrType::CHAR, 2},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        rft.loadData();

        {
            const auto& I = rft.get<int>("I");
            const auto  expect_I = std::vector<int>{ 1, 7, 2, 9 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& S = rft.get<float>("S");
            const auto  expect_S = std::vector<float>{
                3.1f, 4.1f, 59.265f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& Z = rft.get<std::string>("Z");
            const auto  expect_Z = std::vector<std::string>{
                "  Hello", " World" // Trailing blanks trimmed
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(), expect_Z.end());
        }
    }

    {
        auto rft = ::Opm::EclIO::OutputStream::RFT {
            rset, fmt, exist
        };

        rft.write("I2", std::vector<int>   {11, 22, 33});
        rft.write("S2", std::vector<float> {2.71f, 828.1f, 8.218f});
        rft.write("Z2", std::vector<Char8> {
            Char8{"Good B"}, Char8{" ye"}, Char8{ "W0rlD" },
        });
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "FRFT");

        auto rft = ::Opm::EclIO::EclFile{fname};

        BOOST_CHECK(!rft.hasKey("I"));
        BOOST_CHECK(!rft.hasKey("S"));
        BOOST_CHECK(!rft.hasKey("Z"));

        BOOST_CHECK(rft.hasKey("I2"));
        BOOST_CHECK(rft.hasKey("S2"));
        BOOST_CHECK(rft.hasKey("Z2"));

        {
            const auto vectors        = rft.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"I2", Opm::EclIO::eclArrType::INTE, 3},
                Opm::EclIO::EclFile::EclEntry{"S2", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"Z2", Opm::EclIO::eclArrType::CHAR, 3},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        rft.loadData();

        {
            const auto& I = rft.get<int>("I2");
            const auto  expect_I = std::vector<int>{ 11, 22, 33 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& S = rft.get<float>("S2");
            const auto  expect_S = std::vector<float>{
                2.71f, 828.1f, 8.218f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& Z = rft.get<std::string>("Z2");
            const auto  expect_Z = std::vector<std::string>{
                "Good B", " ye", "W0rlD"
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(), expect_Z.end());
        }
    }
}

BOOST_AUTO_TEST_CASE(Formatted_Existing)
{
    using Char8 = ::Opm::EclIO::PaddedOutputString<8>;

    const auto rset  = RSet("CASE");
    const auto fmt   = ::Opm::EclIO::OutputStream::Formatted{ true };
    const auto exist = ::Opm::EclIO::OutputStream::RFT::OpenExisting{ true };

    {
        auto rft = ::Opm::EclIO::OutputStream::RFT {
            rset, fmt, exist
        };

        rft.write("I", std::vector<int>   {1, 7, 2, 9});
        rft.write("S", std::vector<float> {3.1f, 4.1f, 59.265f});
        rft.write("Z", std::vector<Char8> {
            Char8{"  Hello "}, Char8{" World "}
        });
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "FRFT");

        auto rft = ::Opm::EclIO::EclFile{fname};

        BOOST_CHECK(rft.hasKey("I"));
        BOOST_CHECK(rft.hasKey("S"));
        BOOST_CHECK(rft.hasKey("Z"));

        BOOST_CHECK(!rft.hasKey("C"));

        {
            const auto vectors        = rft.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"I", Opm::EclIO::eclArrType::INTE, 4},
                Opm::EclIO::EclFile::EclEntry{"S", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"Z", Opm::EclIO::eclArrType::CHAR, 2},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        rft.loadData();

        {
            const auto& I = rft.get<int>("I");
            const auto  expect_I = std::vector<int>{ 1, 7, 2, 9 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& S = rft.get<float>("S");
            const auto  expect_S = std::vector<float>{
                3.1f, 4.1f, 59.265f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& Z = rft.get<std::string>("Z");
            const auto  expect_Z = std::vector<std::string>{
                "  Hello", " World" // Trailing blanks trimmed
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(), expect_Z.end());
        }
    }

    {
        auto rft = ::Opm::EclIO::OutputStream::RFT {
            rset, fmt, exist
        };

        rft.write("I2", std::vector<int>   {11, 22, 33});
        rft.write("S2", std::vector<float> {2.71f, 828.1f, 8.218f});
        rft.write("Z2", std::vector<Char8> {
            Char8{"Good B"}, Char8{" ye"}, Char8{ "W0rlD" },
        });
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "FRFT");

        auto rft = ::Opm::EclIO::EclFile{fname};

        BOOST_CHECK(rft.hasKey("I"));
        BOOST_CHECK(rft.hasKey("S"));
        BOOST_CHECK(rft.hasKey("Z"));
        BOOST_CHECK(rft.hasKey("I2"));
        BOOST_CHECK(rft.hasKey("S2"));
        BOOST_CHECK(rft.hasKey("Z2"));

        BOOST_CHECK(!rft.hasKey("C"));

        {
            const auto vectors        = rft.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"I", Opm::EclIO::eclArrType::INTE, 4},
                Opm::EclIO::EclFile::EclEntry{"S", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"Z", Opm::EclIO::eclArrType::CHAR, 2},
                Opm::EclIO::EclFile::EclEntry{"I2", Opm::EclIO::eclArrType::INTE, 3},
                Opm::EclIO::EclFile::EclEntry{"S2", Opm::EclIO::eclArrType::REAL, 3},
                Opm::EclIO::EclFile::EclEntry{"Z2", Opm::EclIO::eclArrType::CHAR, 3},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        rft.loadData();

        {
            const auto& I = rft.get<int>("I");
            const auto  expect_I = std::vector<int>{ 1, 7, 2, 9 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& S = rft.get<float>("S");
            const auto  expect_S = std::vector<float>{
                3.1f, 4.1f, 59.265f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& Z = rft.get<std::string>("Z");
            const auto  expect_Z = std::vector<std::string>{
                "  Hello", " World" // Trailing blanks trimmed
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(), expect_Z.end());
        }
        {
            const auto& I = rft.get<int>("I2");
            const auto  expect_I = std::vector<int>{ 11, 22, 33 };
            BOOST_CHECK_EQUAL_COLLECTIONS(I.begin(), I.end(),
                                          expect_I.begin(),
                                          expect_I.end());
        }

        {
            const auto& S = rft.get<float>("S2");
            const auto  expect_S = std::vector<float>{
                2.71f, 828.1f, 8.218f,
            };

            check_is_close(S, expect_S);
        }

        {
            const auto& Z = rft.get<std::string>("Z2");
            const auto  expect_Z = std::vector<std::string>{
                "Good B", " ye", "W0rlD"
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(Z.begin(), Z.end(),
                                          expect_Z.begin(), expect_Z.end());
        }
    }
}

BOOST_AUTO_TEST_SUITE_END() // Class_RFT

// ==========================================================================

BOOST_AUTO_TEST_SUITE(Class_SummarySpecification)

namespace {
    std::string noWGName()
    {
        return ":+:+:+:+";
    }

    int noNum() { return 0; }

    Opm::EclIO::OutputStream::SummarySpecification::StartTime
    start(const int year, const int month, const int day,
          const int hour, const int minute, const int second)
    {
        return Opm::TimeService::mkdatetime(year, month, day, hour, minute, second);
    }

    Opm::EclIO::OutputStream::SummarySpecification::RestartSpecification
    noRestart()
    {
        return { "", -1 };
    }

    Opm::EclIO::OutputStream::SummarySpecification::RestartSpecification
    restartedSimulation()
    {
        //       28 characters = 3x8 + 4
        return { "BASE-RUN-WITH-LONG-CASE-NAME", 123 };
    }

    Opm::EclIO::OutputStream::SummarySpecification::RestartSpecification
    restartedSimulationTooLongBasename()
    {
        return { std::string(73, 'X'), 123 };
    }

    Opm::EclIO::OutputStream::SummarySpecification::Parameters
    summaryParameters()
    {
        auto prm = Opm::EclIO::OutputStream::
            SummarySpecification::Parameters{};

        prm.add("TIME", noWGName(), noNum(), "DAYS");
        prm.add("WBHP", "PROD01", noNum(), "BARSA");
        prm.add("GGOR", "N-PROD", noNum(), "SM3/SM3");
        prm.add("BGSAT", noWGName(), 523, "");

        return prm;
    }
} // Anonymous

BOOST_AUTO_TEST_CASE(Unformatted_Base)
{
    using SMSpec = ::Opm::EclIO::OutputStream::SummarySpecification;

    const auto rset = RSet("CASE");
    const auto fmt  = ::Opm::EclIO::OutputStream::Formatted{ false };
    const auto cartDims = std::array<int,3>{ 46, 112, 22 }; // Norne dimensions

    {
        using UConv = SMSpec::UnitConvention;

        // Invalid unit convention
        const auto uconv = static_cast<UConv>(1729);

        BOOST_CHECK_THROW(SMSpec(rset, fmt, uconv, cartDims, noRestart(),
                                 start(2019, 10, 1, 12, 34, 56),
                                 Opm::TimeService::now()),
                          std::invalid_argument);
    }

    // ========================= METRIC =======================
    {
        const auto uconv = SMSpec::UnitConvention::Metric;

        auto smspec = SMSpec {
            rset, fmt, uconv, cartDims, noRestart(),
            start(2019, 10, 1, 12, 34, 56),
            start(2026, 1, 2, 15, 2, 51)
        };

        smspec.write(summaryParameters(), /* simulationFinished = */ false,
                     /* currentStep = */ 0, /*rprtrst_basic = */ 0);
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "SMSPEC");

        auto smspec = ::Opm::EclIO::EclFile{fname};

        //BOOST_CHECK_MESSAGE(! smspec.hasKey("RESTART"), "SMSPEC File must NOT have 'RESTART'");

        {
            const auto vectors        = smspec.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"INTEHEAD", Opm::EclIO::eclArrType::INTE, 2},
                Opm::EclIO::EclFile::EclEntry{"RESTART", Opm::EclIO::eclArrType::CHAR, 9},
                Opm::EclIO::EclFile::EclEntry{"DIMENS", Opm::EclIO::eclArrType::INTE, 6},
                Opm::EclIO::EclFile::EclEntry{"KEYWORDS", Opm::EclIO::eclArrType::CHAR, 4},
                Opm::EclIO::EclFile::EclEntry{"WGNAMES", Opm::EclIO::eclArrType::CHAR, 4},
                Opm::EclIO::EclFile::EclEntry{"NUMS", Opm::EclIO::eclArrType::INTE, 4},
                Opm::EclIO::EclFile::EclEntry{"UNITS", Opm::EclIO::eclArrType::CHAR, 4},
                Opm::EclIO::EclFile::EclEntry{"STARTDAT", Opm::EclIO::eclArrType::INTE, 6},
                Opm::EclIO::EclFile::EclEntry{"RUNTIMEI", Opm::EclIO::eclArrType::INTE, 50},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        smspec.loadData();

        {
            const auto& Ih = smspec.get<int>("INTEHEAD");
            const auto  expect = std::vector<int>{ 1, 100 };
            BOOST_CHECK_EQUAL_COLLECTIONS(Ih.begin(), Ih.end(),
                                          expect.begin(),
                                          expect.end());
        }

        {
            const auto& D = smspec.get<int>("DIMENS");
            const auto  expect = std::vector<int> {
                4, 46, 112, 22, 0, -1
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(D.begin(), D.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& K = smspec.get<std::string>("KEYWORDS");
            const auto  expect = std::vector<std::string> {
                "TIME", "WBHP", "GGOR", "BGSAT"
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(K.begin(), K.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& W = smspec.get<std::string>("WGNAMES");
            const auto  expect = std::vector<std::string> {
                ":+:+:+:+", "PROD01", "N-PROD", ":+:+:+:+"
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(W.begin(), W.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& N = smspec.get<int>("NUMS");
            const auto  expect = std::vector<int> { 0, 0, 0, 523 };

            BOOST_CHECK_EQUAL_COLLECTIONS(N.begin(), N.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& U = smspec.get<std::string>("UNITS");
            const auto  expect = std::vector<std::string> {
                "DAYS", "BARSA", "SM3/SM3", ""
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(U.begin(), U.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& S = smspec.get<int>("STARTDAT");
            const auto  expect = std::vector<int> {
                1, 10, 2019, 12, 34,
                56 * 1000 * 1000
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(S.begin(), S.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& R = smspec.get<int>("RUNTIMEI");
            auto  expect = std::vector<int>(10, 0);
            expect[0] = 1; // simulation finished
            expect[1] = 0; // first report step index
            expect[2] = 0; // current report step index
            expect[3] = 2026; // Year simulation started
            expect[4] = 1; // Month simulation started
            expect[5] = 2; // Day simulation started
            expect[6] = 15; // Hour simulation started
            expect[7] = 2; // Minute simulation started
            expect[8] = 51; // Second simulation started
            // We neglect the current simulation time in items 10-15 as we cannot really determine it
            // 10th entry is BASIC of RPTRST
            expect[9] = 0;

            for(std::size_t i = 0; i< 9; ++i)
            {
                BOOST_CHECK_EQUAL(R[i], expect[i]);
            }

            for(std::size_t i = 15; i < 34; ++i)
            {
                BOOST_CHECK_EQUAL(R[i], 0);
            }

            BOOST_CHECK_EQUAL(R[34], expect[9]);

            for(std::size_t i = 35; i < 50; ++i)
            {
                BOOST_CHECK_EQUAL(R[i], 0);
            }
        }
    }

    // ========================= FIELD =======================
    {
        const auto uconv = SMSpec::UnitConvention::Field;

        auto smspec = SMSpec {
            rset, fmt, uconv, cartDims, noRestart(),
            start(1970, 1, 1, 0, 0, 0),
            start(2026, 1, 2, 15, 2, 51)
        };

        smspec.write(summaryParameters(), /* simulationFinished = */ true,
                     /* currentStep = */ 3, /*rprtrst_basic = */ 6);
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "SMSPEC");

        auto smspec = ::Opm::EclIO::EclFile{fname};

        {
            const auto vectors        = smspec.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"INTEHEAD", Opm::EclIO::eclArrType::INTE, 2},
                Opm::EclIO::EclFile::EclEntry{"RESTART", Opm::EclIO::eclArrType::CHAR, 9},
                Opm::EclIO::EclFile::EclEntry{"DIMENS", Opm::EclIO::eclArrType::INTE, 6},
                Opm::EclIO::EclFile::EclEntry{"KEYWORDS", Opm::EclIO::eclArrType::CHAR, 4},
                Opm::EclIO::EclFile::EclEntry{"WGNAMES", Opm::EclIO::eclArrType::CHAR, 4},
                Opm::EclIO::EclFile::EclEntry{"NUMS", Opm::EclIO::eclArrType::INTE, 4},
                Opm::EclIO::EclFile::EclEntry{"UNITS", Opm::EclIO::eclArrType::CHAR, 4},
                Opm::EclIO::EclFile::EclEntry{"STARTDAT", Opm::EclIO::eclArrType::INTE, 6},
                Opm::EclIO::EclFile::EclEntry{"RUNTIMEI", Opm::EclIO::eclArrType::INTE, 50},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        smspec.loadData();

        {
            const auto& Ih = smspec.get<int>("INTEHEAD");
            const auto  expect = std::vector<int>{ 2, 100 };
            BOOST_CHECK_EQUAL_COLLECTIONS(Ih.begin(), Ih.end(),
                                          expect.begin(),
                                          expect.end());
        }

        {
            const auto& D = smspec.get<int>("DIMENS");
            const auto  expect = std::vector<int> {
                4, 46, 112, 22, 0, -1
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(D.begin(), D.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& K = smspec.get<std::string>("KEYWORDS");
            const auto  expect = std::vector<std::string> {
                "TIME", "WBHP", "GGOR", "BGSAT"
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(K.begin(), K.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& W = smspec.get<std::string>("WGNAMES");
            const auto  expect = std::vector<std::string> {
                ":+:+:+:+", "PROD01", "N-PROD", ":+:+:+:+"
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(W.begin(), W.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& N = smspec.get<int>("NUMS");
            const auto  expect = std::vector<int> { 0, 0, 0, 523 };

            BOOST_CHECK_EQUAL_COLLECTIONS(N.begin(), N.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& U = smspec.get<std::string>("UNITS");
            const auto  expect = std::vector<std::string> {
                //       (!)      (!)
                "DAYS", "BARSA", "SM3/SM3", ""
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(U.begin(), U.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& S = smspec.get<int>("STARTDAT");
            const auto  expect = std::vector<int> {
                1, 1, 1970, 0, 0, 0
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(S.begin(), S.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& R = smspec.get<int>("RUNTIMEI");
            auto  expect = std::vector<int>(10, 0);
            expect[0] = 2; // simulation finished
            expect[1] = 0; // first report step index
            expect[2] = 3; // current report step index
            expect[3] = 2026; // Year simulation started
            expect[4] = 1; // Month simulation started
            expect[5] = 2; // Day simulation started
            expect[6] = 15; // Hour simulation started
            expect[7] = 2; // Minute simulation started
            expect[8] = 51; // Second simulation started
            // We neglect the current simulation time in items 10-15 as we cannot really determine it
            // 10th entry is BASIC of RPTRST
            expect[9] = 6;

            for(std::size_t i = 0; i< 9; ++i)
            {
                BOOST_CHECK_EQUAL(R[i], expect[i]);
            }

            for(std::size_t i = 15; i < 34; ++i)
            {
                BOOST_CHECK_EQUAL(R[i], 0);
            }

            BOOST_CHECK_EQUAL(R[34], expect[9]);

            for(std::size_t i = 35; i < 50; ++i)
            {
                BOOST_CHECK_EQUAL(R[i], 0);
            }
        }
    }

    // ========================= LAB =======================
    {
        const auto uconv = SMSpec::UnitConvention::Lab;

        auto smspec = SMSpec {
            rset, fmt, uconv, cartDims, noRestart(),
            start(2018, 12, 24, 17, 0, 0),
            Opm::TimeService::now()
        };

        smspec.write(summaryParameters(), /* simulationFinished = */ false,
                     /* currentStep = */ 0, /*rprtrst_basic = */ 0);
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "SMSPEC");

        auto smspec = ::Opm::EclIO::EclFile{fname};

        {
            const auto vectors        = smspec.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"INTEHEAD", Opm::EclIO::eclArrType::INTE, 2},
                Opm::EclIO::EclFile::EclEntry{"RESTART", Opm::EclIO::eclArrType::CHAR, 9},
                Opm::EclIO::EclFile::EclEntry{"DIMENS", Opm::EclIO::eclArrType::INTE, 6},
                Opm::EclIO::EclFile::EclEntry{"KEYWORDS", Opm::EclIO::eclArrType::CHAR, 4},
                Opm::EclIO::EclFile::EclEntry{"WGNAMES", Opm::EclIO::eclArrType::CHAR, 4},
                Opm::EclIO::EclFile::EclEntry{"NUMS", Opm::EclIO::eclArrType::INTE, 4},
                Opm::EclIO::EclFile::EclEntry{"UNITS", Opm::EclIO::eclArrType::CHAR, 4},
                Opm::EclIO::EclFile::EclEntry{"STARTDAT", Opm::EclIO::eclArrType::INTE, 6},
                Opm::EclIO::EclFile::EclEntry{"RUNTIMEI", Opm::EclIO::eclArrType::INTE, 50},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        smspec.loadData();

        {
            const auto& Ih = smspec.get<int>("INTEHEAD");
            const auto  expect = std::vector<int>{ 3, 100 };
            BOOST_CHECK_EQUAL_COLLECTIONS(Ih.begin(), Ih.end(),
                                          expect.begin(),
                                          expect.end());
        }

        {
            const auto& D = smspec.get<int>("DIMENS");
            const auto  expect = std::vector<int> {
                4, 46, 112, 22, 0, -1
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(D.begin(), D.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& K = smspec.get<std::string>("KEYWORDS");
            const auto  expect = std::vector<std::string> {
                "TIME", "WBHP", "GGOR", "BGSAT"
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(K.begin(), K.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& W = smspec.get<std::string>("WGNAMES");
            const auto  expect = std::vector<std::string> {
                ":+:+:+:+", "PROD01", "N-PROD", ":+:+:+:+"
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(W.begin(), W.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& N = smspec.get<int>("NUMS");
            const auto  expect = std::vector<int> { 0, 0, 0, 523 };

            BOOST_CHECK_EQUAL_COLLECTIONS(N.begin(), N.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& U = smspec.get<std::string>("UNITS");
            const auto  expect = std::vector<std::string> {
                //       (!)      (!)
                "DAYS", "BARSA", "SM3/SM3", ""
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(U.begin(), U.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& S = smspec.get<int>("STARTDAT");
            const auto  expect = std::vector<int> {
                24, 12, 2018, 17, 0, 0
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(S.begin(), S.end(),
                                          expect.begin(), expect.end());
        }
    }

    // ========================= PVT-M =======================
    {
        const auto uconv = SMSpec::UnitConvention::Pvt_M;

        auto smspec = SMSpec {
            rset, fmt, uconv, cartDims, noRestart(),
            start(1983, 1, 1, 1, 2, 3),
            Opm::TimeService::now()
        };

        smspec.write(summaryParameters(), /* simulationFinished = */ false,
                     /* currentStep = */ 0, /*rprtrst_basic = */ 0);
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "SMSPEC");

        auto smspec = ::Opm::EclIO::EclFile{fname};

        {
            const auto vectors        = smspec.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"INTEHEAD", Opm::EclIO::eclArrType::INTE, 2},
                Opm::EclIO::EclFile::EclEntry{"RESTART", Opm::EclIO::eclArrType::CHAR, 9},
                Opm::EclIO::EclFile::EclEntry{"DIMENS", Opm::EclIO::eclArrType::INTE, 6},
                Opm::EclIO::EclFile::EclEntry{"KEYWORDS", Opm::EclIO::eclArrType::CHAR, 4},
                Opm::EclIO::EclFile::EclEntry{"WGNAMES", Opm::EclIO::eclArrType::CHAR, 4},
                Opm::EclIO::EclFile::EclEntry{"NUMS", Opm::EclIO::eclArrType::INTE, 4},
                Opm::EclIO::EclFile::EclEntry{"UNITS", Opm::EclIO::eclArrType::CHAR, 4},
                Opm::EclIO::EclFile::EclEntry{"STARTDAT", Opm::EclIO::eclArrType::INTE, 6},
                Opm::EclIO::EclFile::EclEntry{"RUNTIMEI", Opm::EclIO::eclArrType::INTE, 50},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        smspec.loadData();

        {
            const auto& Ih = smspec.get<int>("INTEHEAD");
            const auto  expect = std::vector<int>{ 4, 100 };
            BOOST_CHECK_EQUAL_COLLECTIONS(Ih.begin(), Ih.end(),
                                          expect.begin(),
                                          expect.end());
        }

        {
            const auto& D = smspec.get<int>("DIMENS");
            const auto  expect = std::vector<int> {
                4, 46, 112, 22, 0, -1
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(D.begin(), D.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& K = smspec.get<std::string>("KEYWORDS");
            const auto  expect = std::vector<std::string> {
                "TIME", "WBHP", "GGOR", "BGSAT"
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(K.begin(), K.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& W = smspec.get<std::string>("WGNAMES");
            const auto  expect = std::vector<std::string> {
                ":+:+:+:+", "PROD01", "N-PROD", ":+:+:+:+"
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(W.begin(), W.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& N = smspec.get<int>("NUMS");
            const auto  expect = std::vector<int> { 0, 0, 0, 523 };

            BOOST_CHECK_EQUAL_COLLECTIONS(N.begin(), N.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& U = smspec.get<std::string>("UNITS");
            const auto  expect = std::vector<std::string> {
                //       (!)      (!)
                "DAYS", "BARSA", "SM3/SM3", ""
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(U.begin(), U.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& S = smspec.get<int>("STARTDAT");
            const auto  expect = std::vector<int> {
                1, 1, 1983, 1, 2, 3 * 1000 * 1000
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(S.begin(), S.end(),
                                          expect.begin(), expect.end());
        }
    }
}

BOOST_AUTO_TEST_CASE(Formatted_Restarted)
{
    using SMSpec = ::Opm::EclIO::OutputStream::SummarySpecification;

    const auto rset = RSet("CASE");
    const auto fmt  = ::Opm::EclIO::OutputStream::Formatted{ true };
    const auto cartDims = std::array<int,3>{ 46, 112, 22 }; // Norne dimensions

    // === Restart root name too long =========================
    {
        using UConv = SMSpec::UnitConvention;

        auto smspec = SMSpec {
            rset, fmt, UConv::Pvt_M, cartDims,
            restartedSimulationTooLongBasename(),
            start(2019, 10, 1, 12, 34, 56),
            Opm::TimeService::now()
        };

        // Should *NOT* write RESTART vector (name too long).
        smspec.write(summaryParameters(), /* simulationFinished = */ false,
                     /* currentStep = */ 0, /*rprtrst_basic = */ 0);
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "FSMSPEC");

        auto smspec = ::Opm::EclIO::EclFile{fname};

#if 0
        BOOST_CHECK_MESSAGE(! smspec.hasKey("RESTART"),
                            "SMSPEC file must NOT have RESTART "
                            "data if root name is too long");
#endif
    }

    // ========================= METRIC =======================
    {
        const auto uconv = SMSpec::UnitConvention::Metric;

        auto smspec = SMSpec {
            rset, fmt, uconv, cartDims, restartedSimulation(),
            start(2019, 10, 1, 12, 34, 56),
            start(2026, 1, 2, 15, 2, 51)
        };

        smspec.write(summaryParameters(), /* simulationFinished = */ false,
                     /* currentStep = */ 127, /*rprtrst_basic = */ 0);
    }

    {
        const auto fname = ::Opm::EclIO::OutputStream::
            outputFileName(rset, "FSMSPEC");

        auto smspec = ::Opm::EclIO::EclFile{fname};

        {
            const auto vectors        = smspec.getList();
            const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
                Opm::EclIO::EclFile::EclEntry{"INTEHEAD", Opm::EclIO::eclArrType::INTE, 2},
                Opm::EclIO::EclFile::EclEntry{"RESTART", Opm::EclIO::eclArrType::CHAR, 9},
                Opm::EclIO::EclFile::EclEntry{"DIMENS", Opm::EclIO::eclArrType::INTE, 6},
                Opm::EclIO::EclFile::EclEntry{"KEYWORDS", Opm::EclIO::eclArrType::CHAR, 4},
                Opm::EclIO::EclFile::EclEntry{"WGNAMES", Opm::EclIO::eclArrType::CHAR, 4},
                Opm::EclIO::EclFile::EclEntry{"NUMS", Opm::EclIO::eclArrType::INTE, 4},
                Opm::EclIO::EclFile::EclEntry{"UNITS", Opm::EclIO::eclArrType::CHAR, 4},
                Opm::EclIO::EclFile::EclEntry{"STARTDAT", Opm::EclIO::eclArrType::INTE, 6},
                Opm::EclIO::EclFile::EclEntry{"RUNTIMEI", Opm::EclIO::eclArrType::INTE, 50},
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                          expect_vectors.begin(),
                                          expect_vectors.end());
        }

        smspec.loadData();

        {
            const auto& Ih = smspec.get<int>("INTEHEAD");
            const auto  expect = std::vector<int>{ 1, 100 };
            BOOST_CHECK_EQUAL_COLLECTIONS(Ih.begin(), Ih.end(),
                                          expect.begin(),
                                          expect.end());
        }

        {
            const auto& R = smspec.get<std::string>("RESTART");
            const auto  expect = std::vector<std::string> {
                "BASE-RUN", "-WITH-LO", "NG-CASE-",  // 0 .. 2
                "NAME"    , ""        , ""        ,  // 3 .. 5
                ""        , ""        , ""        ,  // 6 .. 8
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(R.begin(), R.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& D = smspec.get<int>("DIMENS");
            const auto  expect = std::vector<int> {
                4, 46, 112, 22, 0, 123
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(D.begin(), D.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& K = smspec.get<std::string>("KEYWORDS");
            const auto  expect = std::vector<std::string> {
                "TIME", "WBHP", "GGOR", "BGSAT"
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(K.begin(), K.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& W = smspec.get<std::string>("WGNAMES");
            const auto  expect = std::vector<std::string> {
                ":+:+:+:+", "PROD01", "N-PROD", ":+:+:+:+"
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(W.begin(), W.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& N = smspec.get<int>("NUMS");
            const auto  expect = std::vector<int> { 0, 0, 0, 523 };

            BOOST_CHECK_EQUAL_COLLECTIONS(N.begin(), N.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& U = smspec.get<std::string>("UNITS");
            const auto  expect = std::vector<std::string> {
                "DAYS", "BARSA", "SM3/SM3", ""
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(U.begin(), U.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& S = smspec.get<int>("STARTDAT");
            const auto  expect = std::vector<int> {
                1, 10, 2019, 12, 34,
                56 * 1000 * 1000
            };

            BOOST_CHECK_EQUAL_COLLECTIONS(S.begin(), S.end(),
                                          expect.begin(), expect.end());
        }

        {
            const auto& R = smspec.get<int>("RUNTIMEI");
            auto  expect = std::vector<int>(10, 0);
            expect[0] = 1; // simulation finished
            expect[1] = 123; // first report step index
            expect[2] = 127; // current report step index
            expect[3] = 2026; // Year simulation started
            expect[4] = 1; // Month simulation started
            expect[5] = 2; // Day simulation started
            expect[6] = 15; // Hour simulation started
            expect[7] = 2; // Minute simulation started
            expect[8] = 51; // Second simulation started
            // We neglect the current simulation time in items 10-15 as we cannot really determine it
            // 10th entry is BASIC of RPTRST
            expect[9] = 0;

            for(std::size_t i = 0; i< 9; ++i)
            {
                BOOST_CHECK_EQUAL(R[i], expect[i]);
            }

            for(std::size_t i = 15; i < 34; ++i)
            {
                BOOST_CHECK_EQUAL(R[i], 0);
            }

            BOOST_CHECK_EQUAL(R[34], expect[9]);

            for(std::size_t i = 35; i < 50; ++i)
            {
                BOOST_CHECK_EQUAL(R[i], 0);
            }
        }
    }
}

// -----------------------------------------------------------------------
// LGR SMSPEC array tests — verify array ordering and values per Eclipse ref
// -----------------------------------------------------------------------

namespace {
    // Build Parameters with one LGR ("LGR1", 3x3x1) containing 3 vectors
    // plus one global vector (FOPR). Reference: 1LGR case.
    Opm::EclIO::OutputStream::SummarySpecification::Parameters
    lgrParameters_1LGR()
    {
        using lgr = Opm::EclIO::lgr_info;
        auto prm = Opm::EclIO::OutputStream::
            SummarySpecification::Parameters{};

        // Global vector — no LGR
        prm.add("FOPR", ":+:+:+:+", 0, "SM3/DAY");

        // 3 LGR vectors inside LGR1 (3x3x1)
        // LW* well-level vectors: NUMLX/Y/Z = 0 (no cell coordinate)
        // LB* block vectors:       NUMLX/Y/Z = 0 (cell identified by NUMS)
        prm.add("LWBHP", "PROD01",    0, "BARSA",  lgr{"LGR1", {0, 0, 0}});
        prm.add("LWBHP", "PROD02",    0, "BARSA",  lgr{"LGR1", {0, 0, 0}});
        prm.add("LBPR",  ":+:+:+:+", 5, "BARSA",  lgr{"LGR1", {0, 0, 0}});

        return prm;
    }

    // Build Parameters with two LGRs ("LGRA" 2x2x1, "LGRB" 4x4x2),
    // 2 vectors in LGRA and 3 vectors in LGRB. Reference: 2LGR case.
    Opm::EclIO::OutputStream::SummarySpecification::Parameters
    lgrParameters_2LGR()
    {
        using lgr = Opm::EclIO::lgr_info;
        auto prm = Opm::EclIO::OutputStream::
            SummarySpecification::Parameters{};

        // LW* well-level vectors: NUMLX/Y/Z = 0 (no cell coordinate)
        prm.add("LWBHP", "P1", 0, "BARSA",  lgr{"LGRA", {0, 0, 0}});
        prm.add("LWBHP", "P2", 0, "BARSA",  lgr{"LGRA", {0, 0, 0}});

        prm.add("LWBHP", "P3", 0, "BARSA",  lgr{"LGRB", {0, 0, 0}});
        prm.add("LBPR",  ":+:+:+:+", 7, "BARSA",  lgr{"LGRB", {4, 4, 2}});
        prm.add("LBPR",  ":+:+:+:+", 8, "BARSA",  lgr{"LGRB", {4, 4, 2}});

        return prm;
    }
} // Anonymous

BOOST_AUTO_TEST_CASE(LGR_SingleGrid)
{
    // Verify that for a single LGR the SMSPEC output contains:
    //   KEYWORDS → WGNAMES → NUMS → LGRS → NUMLX → NUMLY → NUMLZ
    //   → UNITS → STARTDAT → LGRNAMES → LGRVEC → LGRTIMES → RUNTIMEI
    // And that LGRVEC = 2 + count(vectors in that LGR) = 2+3 = 5.

    using SMSpec = ::Opm::EclIO::OutputStream::SummarySpecification;

    const auto rset     = RSet("LGR1CASE");
    const auto fmt      = ::Opm::EclIO::OutputStream::Formatted{ false };
    const auto cartDims = std::array<int,3>{ 10, 10, 5 };
    const int  step     = 7;

    {
        auto smspec = SMSpec {
            rset, fmt, SMSpec::UnitConvention::Metric, cartDims,
            noRestart(),
            start(2020, 1, 1, 0, 0, 0),
            start(2020, 1, 1, 0, 0, 0)
        };

        smspec.write(lgrParameters_1LGR(), false, step, 0);
    }

    const auto fname = ::Opm::EclIO::OutputStream::
        outputFileName(rset, "SMSPEC");

    auto smspec = ::Opm::EclIO::EclFile{ fname };

    {
        const auto vectors        = smspec.getList();
        const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
            { "INTEHEAD", Opm::EclIO::eclArrType::INTE, 2  },
            { "RESTART",  Opm::EclIO::eclArrType::CHAR, 9  },
            { "DIMENS",   Opm::EclIO::eclArrType::INTE, 6  },
            { "KEYWORDS", Opm::EclIO::eclArrType::CHAR, 4  },
            { "WGNAMES",  Opm::EclIO::eclArrType::CHAR, 4  },
            { "NUMS",     Opm::EclIO::eclArrType::INTE, 4  },
            { "LGRS",     Opm::EclIO::eclArrType::CHAR, 4  },
            { "NUMLX",    Opm::EclIO::eclArrType::INTE, 4  },
            { "NUMLY",    Opm::EclIO::eclArrType::INTE, 4  },
            { "NUMLZ",    Opm::EclIO::eclArrType::INTE, 4  },
            { "UNITS",    Opm::EclIO::eclArrType::CHAR, 4  },
            { "STARTDAT", Opm::EclIO::eclArrType::INTE, 6  },
            { "LGRNAMES", Opm::EclIO::eclArrType::CHAR, 1  },
            { "LGRVEC",   Opm::EclIO::eclArrType::INTE, 1  },
            { "LGRTIMES", Opm::EclIO::eclArrType::INTE, 1  },
            { "RUNTIMEI", Opm::EclIO::eclArrType::INTE, 50 },
        };

        BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                      expect_vectors.begin(),
                                      expect_vectors.end());
    }

    smspec.loadData();

    // LGRNAMES — unique sorted non-blank LGR names
    {
        const auto& L = smspec.get<std::string>("LGRNAMES");
        const auto  expect = std::vector<std::string>{ "LGR1" };
        BOOST_CHECK_EQUAL_COLLECTIONS(L.begin(), L.end(),
                                      expect.begin(), expect.end());
    }

    // LGRVEC — 2 (TIME+YEARS in ROOT.LGR) + 3 vectors = 5
    {
        const auto& V = smspec.get<int>("LGRVEC");
        const auto  expect = std::vector<int>{ 5 };
        BOOST_CHECK_EQUAL_COLLECTIONS(V.begin(), V.end(),
                                      expect.begin(), expect.end());
    }

    // LGRTIMES — currentStep per LGR
    {
        const auto& T = smspec.get<int>("LGRTIMES");
        const auto  expect = std::vector<int>{ step };
        BOOST_CHECK_EQUAL_COLLECTIONS(T.begin(), T.end(),
                                      expect.begin(), expect.end());
    }

    // LGRS — blank for global FOPR, "LGR1" for the 3 LGR vectors
    {
        const auto& L = smspec.get<std::string>("LGRS");
        BOOST_CHECK_EQUAL(L.size(), 4u);
        BOOST_CHECK_EQUAL(L[0], ""); // FOPR is global
        BOOST_CHECK_EQUAL(L[1], "LGR1");
        BOOST_CHECK_EQUAL(L[2], "LGR1");
        BOOST_CHECK_EQUAL(L[3], "LGR1");
    }

    // NUMLX/NUMLY/NUMLZ:
    //   [0] global FOPR                → 0,0,0
    //   [1] LWBHP PROD01 (well-level)  → 0,0,0  (no cell coordinate for LW*)
    //   [2] LWBHP PROD02 (well-level)  → 0,0,0
    //   [3] LBPR                       → 0,0,0  (cell identified by NUMS)
    {
        const auto& X = smspec.get<int>("NUMLX");
        BOOST_CHECK_EQUAL(X[0], 0); // global FOPR
        BOOST_CHECK_EQUAL(X[1], 0); // LWBHP PROD01 — well-level, no cell
        BOOST_CHECK_EQUAL(X[2], 0); // LWBHP PROD02 — well-level, no cell
        BOOST_CHECK_EQUAL(X[3], 0); // LBPR — cell identified by NUMS

        const auto& Y = smspec.get<int>("NUMLY");
        BOOST_CHECK_EQUAL(Y[0], 0);
        BOOST_CHECK_EQUAL(Y[1], 0); // LWBHP PROD01 — well-level, no cell
        BOOST_CHECK_EQUAL(Y[3], 0); // LBPR — cell identified by NUMS

        const auto& Z = smspec.get<int>("NUMLZ");
        BOOST_CHECK_EQUAL(Z[0], 0);
        BOOST_CHECK_EQUAL(Z[1], 0); // LWBHP PROD01 — well-level, no cell
        BOOST_CHECK_EQUAL(Z[3], 0); // LBPR — cell identified by NUMS
    }
}

BOOST_AUTO_TEST_CASE(LGR_PlainVectorsAfterLGRVector)
{
    // A plain vector added after an LGR vector, as the summary writer does,
    // keeps LGRS/NUMLX/NUMLY/NUMLZ as long as KEYWORDS.

    using SMSpec = ::Opm::EclIO::OutputStream::SummarySpecification;
    using lgr = Opm::EclIO::lgr_info;

    const auto rset     = RSet("LGRFIRST");
    const auto fmt      = ::Opm::EclIO::OutputStream::Formatted{ false };
    const auto cartDims = std::array<int,3>{ 10, 10, 5 };

    {
        auto prm = SMSpec::Parameters{};
        prm.add("LBPR",  ":+:+:+:+", 5, "BARSA", lgr{"LGR1", {1, 2, 3}});
        prm.add("FOPR",  ":+:+:+:+", 0, "SM3/DAY");
        prm.add("WOPR",  "PROD01",   0, "SM3/DAY");

        auto smspec = SMSpec {
            rset, fmt, SMSpec::UnitConvention::Metric, cartDims,
            noRestart(),
            start(2020, 1, 1, 0, 0, 0),
            start(2020, 1, 1, 0, 0, 0)
        };

        smspec.write(prm, false, 1, 0);
    }

    auto smspec = ::Opm::EclIO::EclFile{
        ::Opm::EclIO::OutputStream::outputFileName(rset, "SMSPEC")
    };
    smspec.loadData();

    const auto& L = smspec.get<std::string>("LGRS");
    const auto& X = smspec.get<int>("NUMLX");
    const auto& Y = smspec.get<int>("NUMLY");
    const auto& Z = smspec.get<int>("NUMLZ");
    BOOST_CHECK_EQUAL(smspec.get<std::string>("KEYWORDS").size(), 3u);
    BOOST_CHECK_EQUAL(L.size(), 3u);
    BOOST_CHECK_EQUAL(X.size(), 3u);
    BOOST_CHECK_EQUAL(Y.size(), 3u);
    BOOST_CHECK_EQUAL(Z.size(), 3u);

    BOOST_CHECK_EQUAL(L[0], "LGR1");
    BOOST_CHECK_EQUAL(L[1], "");
    BOOST_CHECK_EQUAL(L[2], "");
    BOOST_CHECK_EQUAL(X[0], 1);
    BOOST_CHECK_EQUAL(Y[0], 2);
    BOOST_CHECK_EQUAL(Z[0], 3);
    BOOST_CHECK_EQUAL(X[2], 0);
    BOOST_CHECK_EQUAL(Y[2], 0);
    BOOST_CHECK_EQUAL(Z[2], 0);
}

BOOST_AUTO_TEST_CASE(LGR_TwoGrids)
{
    // Verify LGRVEC and LGRTIMES for two LGRs:
    //   LGRA: 2 vectors → LGRVEC[0] = 2+2 = 4
    //   LGRB: 3 vectors → LGRVEC[1] = 2+3 = 5
    // LGRTIMES: {step, step} for both LGRs.

    using SMSpec = ::Opm::EclIO::OutputStream::SummarySpecification;

    const auto rset     = RSet("LGR2CASE");
    const auto fmt      = ::Opm::EclIO::OutputStream::Formatted{ false };
    const auto cartDims = std::array<int,3>{ 20, 20, 5 };
    const int  step     = 13;

    {
        auto smspec = SMSpec {
            rset, fmt, SMSpec::UnitConvention::Metric, cartDims,
            noRestart(),
            start(2021, 6, 1, 0, 0, 0),
            start(2021, 6, 1, 0, 0, 0)
        };

        smspec.write(lgrParameters_2LGR(), false, step, 0);
    }

    const auto fname = ::Opm::EclIO::OutputStream::
        outputFileName(rset, "SMSPEC");

    auto smspec = ::Opm::EclIO::EclFile{ fname };

    {
        const auto vectors        = smspec.getList();
        const auto expect_vectors = std::vector<Opm::EclIO::EclFile::EclEntry>{
            { "INTEHEAD", Opm::EclIO::eclArrType::INTE, 2  },
            { "RESTART",  Opm::EclIO::eclArrType::CHAR, 9  },
            { "DIMENS",   Opm::EclIO::eclArrType::INTE, 6  },
            { "KEYWORDS", Opm::EclIO::eclArrType::CHAR, 5  },
            { "WGNAMES",  Opm::EclIO::eclArrType::CHAR, 5  },
            { "NUMS",     Opm::EclIO::eclArrType::INTE, 5  },
            { "LGRS",     Opm::EclIO::eclArrType::CHAR, 5  },
            { "NUMLX",    Opm::EclIO::eclArrType::INTE, 5  },
            { "NUMLY",    Opm::EclIO::eclArrType::INTE, 5  },
            { "NUMLZ",    Opm::EclIO::eclArrType::INTE, 5  },
            { "UNITS",    Opm::EclIO::eclArrType::CHAR, 5  },
            { "STARTDAT", Opm::EclIO::eclArrType::INTE, 6  },
            { "LGRNAMES", Opm::EclIO::eclArrType::CHAR, 2  },
            { "LGRVEC",   Opm::EclIO::eclArrType::INTE, 2  },
            { "LGRTIMES", Opm::EclIO::eclArrType::INTE, 2  },
            { "RUNTIMEI", Opm::EclIO::eclArrType::INTE, 50 },
        };

        BOOST_CHECK_EQUAL_COLLECTIONS(vectors.begin(), vectors.end(),
                                      expect_vectors.begin(),
                                      expect_vectors.end());
    }

    smspec.loadData();

    // LGRNAMES — sorted: LGRA before LGRB
    {
        const auto& L = smspec.get<std::string>("LGRNAMES");
        BOOST_CHECK_EQUAL(L.size(), 2u);
        BOOST_CHECK_EQUAL(L[0], "LGRA");
        BOOST_CHECK_EQUAL(L[1], "LGRB");
    }

    // LGRVEC — LGRA: 2+2=4, LGRB: 2+3=5
    {
        const auto& V = smspec.get<int>("LGRVEC");
        BOOST_REQUIRE_EQUAL(V.size(), 2u);
        BOOST_CHECK_EQUAL(V[0], 4); // LGRA
        BOOST_CHECK_EQUAL(V[1], 5); // LGRB
    }

    // LGRTIMES — both LGRs at same currentStep
    {
        const auto& T = smspec.get<int>("LGRTIMES");
        BOOST_REQUIRE_EQUAL(T.size(), 2u);
        BOOST_CHECK_EQUAL(T[0], step);
        BOOST_CHECK_EQUAL(T[1], step);
    }
}

BOOST_AUTO_TEST_CASE(NoLGR_guard)
{
    // Verify that a SMSPEC with only global (non-LGR) vectors omits the
    // LGR metadata arrays entirely: LGRS, NUMLX, NUMLY, NUMLZ, LGRNAMES,
    // LGRVEC, LGRTIMES must NOT appear in the output.

    using SMSpec = ::Opm::EclIO::OutputStream::SummarySpecification;

    const auto rset     = RSet("NOLGR");
    const auto fmt      = ::Opm::EclIO::OutputStream::Formatted{ false };
    const auto cartDims = std::array<int,3>{ 10, 10, 5 };
    const int  step     = 3;

    auto prm = SMSpec::Parameters{};
    prm.add("FOPR", ":+:+:+:+", 0, "SM3/DAY");
    prm.add("FWCT", ":+:+:+:+", 0, "1");

    {
        auto smspec = SMSpec {
            rset, fmt, SMSpec::UnitConvention::Metric, cartDims,
            noRestart(),
            start(2022, 1, 1, 0, 0, 0),
            start(2022, 1, 1, 0, 0, 0)
        };
        smspec.write(prm, false, step, 0);
    }

    const auto fname = ::Opm::EclIO::OutputStream::
        outputFileName(rset, "SMSPEC");
    auto smspec = ::Opm::EclIO::EclFile{ fname };

    // LGR arrays must be absent
    const auto names = smspec.getList();
    const auto hasArray = [&names](const std::string& kw) {
        return std::any_of(names.begin(), names.end(),
                           [&kw](const auto& e) { return std::get<0>(e) == kw; });
    };

    BOOST_CHECK(!hasArray("LGRS"));
    BOOST_CHECK(!hasArray("NUMLX"));
    BOOST_CHECK(!hasArray("NUMLY"));
    BOOST_CHECK(!hasArray("NUMLZ"));
    BOOST_CHECK(!hasArray("LGRNAMES"));
    BOOST_CHECK(!hasArray("LGRVEC"));
    BOOST_CHECK(!hasArray("LGRTIMES"));

    // But core arrays must still be present
    BOOST_CHECK(hasArray("KEYWORDS"));
    BOOST_CHECK(hasArray("WGNAMES"));
    BOOST_CHECK(hasArray("NUMS"));
    BOOST_CHECK(hasArray("UNITS"));
}

BOOST_AUTO_TEST_CASE(LGR_AllLGR_NoGlobal)
{
    // Verify that a SMSPEC with only LGR vectors (no global like FOPR)
    // still correctly writes all LGR metadata arrays.

    using SMSpec = ::Opm::EclIO::OutputStream::SummarySpecification;
    using lgr    = Opm::EclIO::lgr_info;

    const auto rset     = RSet("LGRONLYCASE");
    const auto fmt      = ::Opm::EclIO::OutputStream::Formatted{ false };
    const auto cartDims = std::array<int,3>{ 10, 10, 5 };
    const int  step     = 5;

    auto prm = SMSpec::Parameters{};
    prm.add("LWBHP", "INJ01", 0, "BARSA", lgr{"LGR1", {0, 0, 0}});
    prm.add("LWBHP", "INJ02", 0, "BARSA", lgr{"LGR1", {0, 0, 0}});

    {
        auto smspec = SMSpec {
            rset, fmt, SMSpec::UnitConvention::Metric, cartDims,
            noRestart(),
            start(2023, 3, 15, 0, 0, 0),
            start(2023, 3, 15, 0, 0, 0)
        };
        smspec.write(prm, false, step, 0);
    }

    const auto fname = ::Opm::EclIO::OutputStream::
        outputFileName(rset, "SMSPEC");
    auto smspec = ::Opm::EclIO::EclFile{ fname };

    const auto names = smspec.getList();
    const auto hasArray = [&names](const std::string& kw) {
        return std::any_of(names.begin(), names.end(),
                           [&kw](const auto& e) { return std::get<0>(e) == kw; });
    };

    // LGR arrays must be present
    BOOST_CHECK(hasArray("LGRS"));
    BOOST_CHECK(hasArray("NUMLX"));
    BOOST_CHECK(hasArray("NUMLY"));
    BOOST_CHECK(hasArray("NUMLZ"));
    BOOST_CHECK(hasArray("LGRNAMES"));
    BOOST_CHECK(hasArray("LGRVEC"));
    BOOST_CHECK(hasArray("LGRTIMES"));

    smspec.loadData();

    // LGRNAMES — only LGR1
    const auto& L = smspec.get<std::string>("LGRNAMES");
    BOOST_REQUIRE_EQUAL(L.size(), 1u);
    BOOST_CHECK_EQUAL(L[0], "LGR1");

    // LGRVEC — 2 + 2 vectors = 4
    const auto& V = smspec.get<int>("LGRVEC");
    BOOST_REQUIRE_EQUAL(V.size(), 1u);
    BOOST_CHECK_EQUAL(V[0], 4);
}

BOOST_AUTO_TEST_SUITE_END() // Class_SummarySpecification
